#include "io/XisfReader.h"

#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QXmlStreamReader>
#include <QtEndian>
#include <algorithm>
#include <cstring>
#include "core/Convert.h"

#include <libxisf.h>   // from https://gitea.nouspiro.space/nou/libXISF

// -----------------------------------------------------------------------------
// IMPORTANT: libXISF's exact identifiers (method names, enum spellings) can vary
// between releases. The calls below follow the common API shape; if your
// installed headers differ, adjust the marked lines — the surrounding logic is
// unaffected because everything funnels into the shared ImageData model.
// -----------------------------------------------------------------------------

namespace astro::io {

static SampleFormat xisfFormat(LibXISF::Image::SampleFormat f) {
    using SF = LibXISF::Image::SampleFormat;
    switch (f) {
        case SF::UInt8:   return SampleFormat::UInt8;
        case SF::UInt16:  return SampleFormat::UInt16;
        case SF::UInt32:  return SampleFormat::UInt32;
        case SF::Float32: return SampleFormat::Float32;
        case SF::Float64: return SampleFormat::Float64;
        default:          return SampleFormat::Float32;   // UInt64 / Complex* unhandled here
    }
}

static QString xisfTypeString(LibXISF::Image::SampleFormat f) {
    using SF = LibXISF::Image::SampleFormat;
    switch (f) {
        case SF::UInt8:   return "8-bit unsigned int";
        case SF::UInt16:  return "16-bit unsigned int";
        case SF::UInt32:  return "32-bit unsigned int";
        case SF::Float32: return "32-bit float";
        case SF::Float64: return "64-bit float";
        default:          return "unsupported sample format";
    }
}

// libXISF exposes no file-level properties API, and what it returns for an
// image property is a string that loses digits (see scanXmlProperties). The
// monolithic XISF header is plain XML at a fixed offset, so scan it ourselves:
// scalars from the value attribute, F64Vector/F64Matrix decoded from inline
// base64 or attached blocks.
DisplayFunction parseDisplayFunction(const QString& m, const QString& s, const QString& h) {
    DisplayFunction df;
    auto fill = [](const QString& attr, double out[4]) -> bool {
        const QStringList parts = attr.split(QLatin1Char(':'));
        if (parts.size() < 3) return false;
        for (int i = 0; i < parts.size() && i < 4; ++i) {
            bool ok = false;
            out[i] = parts[i].toDouble(&ok);
            if (!ok) return false;
        }
        return true;
    };
    df.valid = fill(m, df.m) && fill(s, df.s) && fill(h, df.h);
    return df;
}

//
// Which value wins when libXISF has already given one for the same id:
//  - Floating-point values: ours. Variant::toString() of libXISF 0.2.18 prints
//    an F64Vector with six significant digits and a Float32/Float64 scalar
//    with six decimals, and PixInsight stores the reference point of an
//    astrometric solution as two F64Vectors: (55.248510357232,
//    -35.280151534591) came back as (55.2485, -35.2802), 0.18" away
//    (docs/DECISIONS.md, 2027-01-01). Here a scalar keeps the text PixInsight
//    wrote, and a vector or matrix is printed with the fewest digits that
//    give back the same double.
//  - Everything else (strings, integers, time points, compressed blocks,
//    which only libXISF decodes): libXISF's.
static void scanXmlProperties(const QString& path, QVariantMap& props,
                              DisplayFunction* displayFn) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    if (f.read(8) != QByteArray("XISF0100", 8)) return;
    quint32 hlen = 0;
    if (f.read(reinterpret_cast<char*>(&hlen), 4) != 4) return;
    hlen = qFromLittleEndian(hlen);
    f.seek(16);                                    // 8 signature + 4 length + 4 reserved
    const QByteArray xml = f.read(hlen);

    QXmlStreamReader x(xml);
    while (!x.atEnd()) {
        if (x.readNext() != QXmlStreamReader::StartElement) continue;
        if (displayFn && x.name() == QLatin1String("DisplayFunction")) {
            // The producing app's screen stretch (PixInsight's STF) — read so
            // the image can open looking exactly as it did there.
            const QXmlStreamAttributes a = x.attributes();
            *displayFn = parseDisplayFunction(
                a.value(QLatin1String("m")).toString(),
                a.value(QLatin1String("s")).toString(),
                a.value(QLatin1String("h")).toString());
            continue;
        }
        if (x.name() != QLatin1String("Property")) continue;
        const QXmlStreamAttributes attrs = x.attributes();
        const QString id   = attrs.value(QLatin1String("id")).toString();
        const QString type = attrs.value(QLatin1String("type")).toString();
        if (id.isEmpty()) continue;

        QString value = attrs.value(QLatin1String("value")).toString();
        // True when `value` is exact where libXISF's string is not.
        bool exact = !value.isEmpty() && (type == QLatin1String("Float32") ||
                                          type == QLatin1String("Float64"));
        if (value.isEmpty()) {
            const QString loc = attrs.value(QLatin1String("location")).toString();
            QByteArray raw;
            if (attrs.hasAttribute(QLatin1String("compression"))) {
                // The bytes are not the values: leave the block to libXISF.
            } else if (loc.startsWith(QLatin1String("inline"))) {
                raw = QByteArray::fromBase64(x.readElementText().toLatin1());
            } else if (loc.startsWith(QLatin1String("attachment:"))) {
                const QStringList parts = loc.split(QLatin1Char(':'));
                if (parts.size() >= 3) {
                    const qint64 pos = parts[1].toLongLong(), size = parts[2].toLongLong();
                    if (pos > 0 && size > 0) { f.seek(pos); raw = f.read(size); }
                }
            } else {
                value = x.readElementText().trimmed();   // e.g. String element text
            }
            if (!raw.isEmpty()) {
                if (type.startsWith(QLatin1String("F64"))) {         // F64Vector / F64Matrix, LE doubles
                    const double* d = reinterpret_cast<const double*>(raw.constData());
                    QStringList vals;
                    for (qsizetype i = 0; i < raw.size() / 8; ++i)
                        vals << QString::number(d[i], 'g', QLocale::FloatingPointShortest);
                    value = vals.join(QLatin1String(", "));
                    exact = true;
                    const QString rows = attrs.value(QLatin1String("rows")).toString();
                    const QString cols = attrs.value(QLatin1String("columns")).toString();
                    if (!rows.isEmpty() && !cols.isEmpty())
                        value = QStringLiteral("[%1×%2] %3").arg(rows, cols, value);
                } else if (type == QLatin1String("String")) {
                    value = QString::fromUtf8(raw);
                }
            }
        }
        if (!value.isEmpty() && (exact || !props.contains(id)))
            props.insert(id, value);
    }
}

bool XisfReader::canRead(const QString& path) const {
    if (QFileInfo(path).suffix().toLower() == "xisf") return true;
    // Magic: a monolithic XISF file starts with the ASCII signature "XISF0100".
    QFile f(path);
    if (f.open(QIODevice::ReadOnly))
        return f.read(8) == QByteArray("XISF0100", 8);
    return false;
}

LoadResult XisfReader::load(const QString& path, const LoadOptions& opts) const {
    LoadResult r;
    try {
        LibXISF::XISFReader reader;
        reader.open(path.toStdString());                 // parses header, mmaps blocks

        if (reader.imagesCount() == 0) {
            r.error = QStringLiteral("XISF contains no images");
            return r;
        }

        // libXISF decompresses (zlib/LZ4/Zstd), un-shuffles and normalises to
        // native byte order, returning planar pixel data — a direct match for
        // ImageData's layout.
        const LibXISF::Image& im = reader.getImage(0);

        const int w  = im.width();
        const int h  = im.height();
        const int ch = im.channelCount();
        const SampleFormat fmt = xisfFormat(im.sampleFormat());
        const ColorSpace   cs  = (im.colorSpace() == LibXISF::Image::RGB)
                                     ? ColorSpace::RGB : ColorSpace::Gray;

        ImageData img(w, h, ch, fmt, cs);
        const std::size_t n = std::min<std::size_t>(img.byteSize(), im.imageDataSize());
        std::memcpy(img.bytes().data(), im.imageData(), n);

        // Embedded ICC profile (libXISF decompresses it): carried to the
        // display layer, which renders through it so colours match the
        // colour-managed look of the producing application (PixInsight).
        const LibXISF::ByteArray& icc = im.iccProfile();
        if (icc.size() > 0)
            r.header.iccProfile = QByteArray(icc.data(), qsizetype(icc.size()));

        // FITS keywords are embedded in XISF — surface them via the same header.
        // Unquote/trim values (PI writes them as FITS-card strings) so numeric
        // parsing (e.g. the WCS solution) sees clean numbers.
        for (const auto& kw : im.fitsKeywords()) {
            QString v = QString::fromStdString(kw.value).trimmed();
            if (v.startsWith('\'') && v.endsWith('\'') && v.size() >= 2)
                v = v.mid(1, v.size() - 2).trimmed();
            r.header.cards.push_back({ QString::fromStdString(kw.name),
                                       v,
                                       QString::fromStdString(kw.comment) });
        }

        // Richer XISF typed properties (exposure, camera, processing history...).
        for (const auto& p : im.imageProperties())
            r.header.properties.insert(QString::fromStdString(p.id),
                                       QString::fromStdString(p.value.toString()));

        // Then the XML header itself: the properties libXISF did not return,
        // and the floating-point ones again, at full precision (PixInsight
        // stores the astrometric solution as F64Vector/F64Matrix properties).
        scanXmlProperties(path, r.header.properties, &r.header.displayFn);

        // Promote integer images to Float32 (XISF integers normalize to [0,1]).
        if (opts.promoteToFloat && img.format() != SampleFormat::Float32)
            img = toFloat32(img, /*normalizeIntegers=*/true);

        // Orientation info for the Info panel.
        r.header.container = "XISF";
        r.header.nativeType = xisfTypeString(im.sampleFormat());
        r.header.structure << QStringLiteral("Image 0: %1\u00d7%2\u00d7%3, %4, %5")
                                  .arg(w).arg(h).arg(ch)
                                  .arg(xisfTypeString(im.sampleFormat()),
                                       cs == ColorSpace::RGB ? "RGB" : "Gray");
        if (reader.imagesCount() > 1)
            r.header.structure << QStringLiteral("(+ %1 more image%2 in file)")
                                      .arg(reader.imagesCount() - 1)
                                      .arg(reader.imagesCount() - 1 == 1 ? "" : "s");

        r.image = std::move(img);
        r.ok    = true;
    } catch (const std::exception& e) {
        r.error = QString::fromUtf8(e.what());
    }
    return r;
}

} // namespace astro::io
