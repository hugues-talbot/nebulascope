// IO round-trip tests: write with each backend, read back, compare pixels.
// These catch format-interop regressions (sample scaling, layout, headers) —
// e.g. the XISF float-normalization requirement is asserted here.
#include "nstest.h"
#include "core/ImageCache.h"
#include "core/ImageData.h"
#include "core/Wcs.h"
#include "io/ImageReader.h"
#include "io/ImageWriter.h"
#include <QFile>
#include <QTemporaryDir>
#include <QString>
#include <cmath>
#include "io/XisfReader.h"
#include "io/FitsReader.h"
#include <atomic>
#include <thread>
#include <cstring>
#include <vector>

using namespace astro;

static ImageData makePattern(int w, int h, int ch, float lo, float hi) {
    ImageData img(w, h, ch, SampleFormat::Float32,
                  ch == 3 ? ColorSpace::RGB : ColorSpace::Gray);
    const std::size_t n = img.samplesPerChannel();
    for (int c = 0; c < ch; ++c) {
        float* p = img.plane<float>(c);
        for (std::size_t i = 0; i < n; ++i)
            p[i] = lo + (hi - lo) * float((i * (c + 1)) % n) / float(n - 1);
    }
    return img;
}

// Round-trip through `ext`; returns max |in-out| after undoing a linear
// rescale fitted from the data (some writers normalize the stored range).
static double roundTripError(const QString& dir, const char* ext,
                             const ImageData& src, bool allowRescale) {
    const QString path = dir + "/rt." + ext;
    io::SaveResult sr = io::saveImage(path, src, {});
    if (!sr.ok) return 1e9;
    io::LoadResult lr = io::loadImage(path);
    if (!lr.ok || !lr.image.isValid()) return 1e9;
    if (lr.image.width() != src.width() || lr.image.height() != src.height() ||
        lr.image.channels() != src.channels()) return 1e9;

    double worst = 0.0;
    const std::size_t n = src.samplesPerChannel();
    for (int c = 0; c < src.channels(); ++c) {
        const float* a = src.plane<float>(c);
        const float* b = lr.image.plane<float>(c);
        double s = 1.0, o = 0.0;
        if (allowRescale) {
            // Fit out = s*in + o from the data extremes.
            float amin = a[0], amax = a[0], bmin = b[0], bmax = b[0];
            for (std::size_t i = 0; i < n; ++i) {
                amin = std::min(amin, a[i]); amax = std::max(amax, a[i]);
                bmin = std::min(bmin, b[i]); bmax = std::max(bmax, b[i]);
            }
            if (amax > amin) { s = double(bmax - bmin) / double(amax - amin); o = bmin - s * amin; }
        }
        for (std::size_t i = 0; i < n; ++i)
            worst = std::max(worst, std::fabs(double(b[i]) - (s * double(a[i]) + o)));
    }
    return worst;
}

NS_TEST(fits_roundtrip_float_exact) {
    QTemporaryDir tmp;
    NS_CHECK(tmp.isValid());
    ImageData img = makePattern(64, 48, 1, -3.5f, 1200.0f);
    NS_CHECK(roundTripError(tmp.path(), "fits", img, false) < 1e-4);
}

NS_TEST(fits_roundtrip_rgb) {
    QTemporaryDir tmp;
    ImageData img = makePattern(32, 32, 3, 0.0f, 1.0f);
    NS_CHECK(roundTripError(tmp.path(), "fits", img, false) < 1e-5);
}

NS_TEST(xisf_roundtrip_unit_range_exact) {
    // Data already in [0,1] must round-trip without rescaling.
    QTemporaryDir tmp;
    ImageData img = makePattern(64, 48, 3, 0.0f, 1.0f);
    NS_CHECK(roundTripError(tmp.path(), "xisf", img, false) < 1e-5);
}

NS_TEST(xisf_writes_normalized_floats) {
    // PixInsight interop: float XISF output must land in [0,1] even when the
    // source range is wild (the writer records NSSCALE/NSZERO instead).
    QTemporaryDir tmp;
    ImageData img = makePattern(48, 32, 1, 100.0f, 60000.0f);
    const QString path = tmp.path() + "/norm.xisf";
    NS_CHECK(io::saveImage(path, img, {}).ok);
    io::LoadResult lr = io::loadImage(path);
    NS_CHECK(lr.ok);
    const float* p = lr.image.plane<float>(0);
    float mn = p[0], mx = p[0];
    for (std::size_t i = 0; i < lr.image.samplesPerChannel(); ++i) {
        mn = std::min(mn, p[i]); mx = std::max(mx, p[i]);
    }
    NS_CHECK(mn >= -1e-4f && mx <= 1.0f + 1e-4f);
    // And the shape survives the linear rescale.
    NS_CHECK(roundTripError(tmp.path(), "xisf", img, true) < 1e-3 * 60000.0);
}

NS_TEST(xisf_compressed_roundtrip_all_codecs) {
    // Every codec (with byte shuffling) must engage in the file and round-trip
    // exactly. The XML header is checked so a silent fallback to uncompressed
    // blocks can't masquerade as a pass.
    QTemporaryDir tmp;
    using C = io::SaveOptions::Compression;
    const struct { C codec; const char* attr; } cases[] = {
        { C::None,  nullptr },
        { C::Zlib,  "compression=\"zlib+sh:" },
        { C::LZ4,   "compression=\"lz4+sh:" },
        { C::LZ4HC, "compression=\"lz4hc+sh:" },
        { C::Zstd,  "compression=\"" },   // zstd, or zlib where compiled out
    };
    ImageData img = makePattern(64, 48, 3, 0.0f, 1.0f);
    int idx = 0;
    for (const auto& tc : cases) {
        const QString path = tmp.path() + QString("/codec%1.xisf").arg(idx++);
        io::SaveOptions opts;
        opts.xisfCompression = tc.codec;
        NS_CHECK(io::saveImage(path, img, {}, opts).ok);

        QFile f(path);
        NS_CHECK(f.open(QIODevice::ReadOnly));
        const QByteArray head = f.read(4096);
        if (tc.attr) NS_CHECK(head.contains(tc.attr));
        else         NS_CHECK(!head.contains("compression=\""));

        io::LoadResult lr = io::loadImage(path);
        NS_CHECK(lr.ok && lr.image.isValid());
        double worst = 0.0;
        for (int c = 0; c < img.channels(); ++c) {
            const float* a = img.plane<float>(c);
            const float* b = lr.image.plane<float>(c);
            for (std::size_t i = 0; i < img.samplesPerChannel(); ++i)
                worst = std::max(worst, std::fabs(double(b[i]) - double(a[i])));
        }
        NS_CHECK(worst < 1e-5);
    }
}

NS_TEST(pixinsight_written_xisf_interop) {
    // Fixtures written by PixInsight itself (64x64 RGB crop of an HII
    // region, saved four ways). Every variant must decode to the same
    // pixels — this tests the read direction our own round-trips can't:
    // a symmetric reader/writer bug passes round-trips but fails here.
    const QString dir = QStringLiteral(NS_TESTDATA_DIR);
    io::LoadResult ref = io::loadImage(dir + "/pi_f32_plain.xisf");
    NS_CHECK(ref.ok && ref.image.isValid());
    NS_CHECK(ref.image.width() == 64 && ref.image.height() == 64 &&
             ref.image.channels() == 3);
    // PixInsight float convention: samples in [0,1], with real signal.
    float mn = 1e9f, mx = -1e9f;
    for (int c = 0; c < 3; ++c) {
        const float* p = ref.image.plane<float>(c);
        for (std::size_t i = 0; i < ref.image.samplesPerChannel(); ++i) {
            mn = std::min(mn, p[i]); mx = std::max(mx, p[i]);
        }
    }
    NS_CHECK(mn >= 0.0f && mx <= 1.0f && mx > mn);

    // Compressed variants (zstd+shuffle, zlib+shuffle): bit-identical.
    for (const char* name : { "/pi_f32_zstd.xisf", "/pi_f32_zlib.xisf" }) {
        io::LoadResult r = io::loadImage(dir + name);
        NS_CHECK(r.ok && r.image.isValid());
        bool same = r.image.width() == 64 && r.image.height() == 64 &&
                    r.image.channels() == 3;
        for (int c = 0; same && c < 3; ++c)
            same = std::memcmp(r.image.plane<float>(c), ref.image.plane<float>(c),
                               ref.image.samplesPerChannel() * sizeof(float)) == 0;
        NS_CHECK(same);
    }

    // UInt16 variant: reader promotes + normalizes to [0,1] — must agree
    // with the float original to 16-bit quantization.
    io::LoadResult u16 = io::loadImage(dir + "/pi_u16_plain.xisf");
    NS_CHECK(u16.ok && u16.image.isValid());
    double worst = 0.0;
    for (int c = 0; c < 3; ++c) {
        const float* a = ref.image.plane<float>(c);
        const float* b = u16.image.plane<float>(c);
        for (std::size_t i = 0; i < ref.image.samplesPerChannel(); ++i)
            worst = std::max(worst, std::fabs(double(a[i]) - double(b[i])));
    }
    NS_CHECK(worst <= 1.0 / 65535.0 + 1e-7);
}

NS_TEST(xisf_compression_subblocks_with_stored_ones) {
    // PixInsight 1.9.6 (XISF specification, Revision 2) writes a compressed
    // block as independent subblocks and stores those that do not shrink
    // uncompressed, with equal compressed and uncompressed lengths. The
    // fixtures hold the pixels of pi_f32_plain.xisf encoded that way
    // (tests/testdata/make_subblock_fixtures.py): 12 subblocks each, some
    // stored, some compressed. Reading them needs libXISF 0.2.18 or later;
    // an older library fails here with "ZSTD decompression failed".
    const QString dir = QStringLiteral(NS_TESTDATA_DIR);
    io::LoadResult ref = io::loadImage(dir + "/pi_f32_plain.xisf");
    NS_CHECK(ref.ok && ref.image.isValid());
    for (const char* name : { "/sub_zstd_sh.xisf", "/sub_zlib_sh.xisf" }) {
        io::LoadResult r = io::loadImage(dir + name);
        NS_CHECK(r.ok && r.image.isValid());
        if (!r.ok) { std::printf("  %s: %s\n", name, r.error.toUtf8().constData()); continue; }
        bool same = r.image.width() == ref.image.width() &&
                    r.image.height() == ref.image.height() &&
                    r.image.channels() == ref.image.channels();
        for (int c = 0; same && c < ref.image.channels(); ++c)
            same = std::memcmp(r.image.plane<float>(c), ref.image.plane<float>(c),
                               ref.image.samplesPerChannel() * sizeof(float)) == 0;
        NS_CHECK(same);
    }
}

// The asynchronous display decode puts CFITSIO on a worker thread while the
// interface thread probes the SAME file for its HDUs. CFITSIO built without
// reentrancy (the Windows build) shares one internal structure between two
// opens of a file, so this used to abort intermittently; every entry now
// holds io::fitsMutex(). The test is the collision itself, many times over.
NS_TEST(fits_probe_and_load_from_two_threads) {
    const QString path = QStringLiteral(NS_TESTDATA_DIR "/cfa_asiair_rggb.fits");
    std::atomic<int> loadFailures{0}, probeFailures{0};
    std::thread worker([&] {
        for (int i = 0; i < 200; ++i) {
            const io::LoadResult r = io::loadImage(path, {});
            if (!r.ok || !r.image.isValid()) ++loadFailures;
        }
    });
    for (int i = 0; i < 200; ++i)
        if (io::listFitsImageHdus(path).isEmpty()) ++probeFailures;
    worker.join();
    NS_CHECK(loadFailures.load() == 0);
    NS_CHECK(probeFailures.load() == 0);
}

NS_TEST(fits_writes_typed_cards) {
    // Numbers must land as NUMERIC cards, not quoted strings — and quoted
    // strings must come out single-quoted, not doubled.
    QTemporaryDir tmp;
    ImageData img = makePattern(8, 8, 1, 0.0f, 1.0f);
    ImageHeader h;
    h.cards.push_back({ "FOCALLEN", "1672.4416", "focal length" });
    h.cards.push_back({ "XBINNING", "2", "binning" });
    h.cards.push_back({ "DATE-OBS", "'2026-04-25T12:00:00.000'", "date" });
    const QString path = tmp.path() + "/typed.fits";
    NS_CHECK(io::saveImage(path, img, h).ok);
    QFile f(path);
    NS_CHECK(f.open(QIODevice::ReadOnly));
    const QByteArray raw = f.read(8 * 2880);
    bool focOk = false, binOk = false, dateOk = false;
    for (int i = 0; i + 80 <= raw.size(); i += 80) {
        const QByteArray c = raw.mid(i, 80);
        if (c.startsWith("FOCALLEN")) focOk  = !c.contains('\'') && c.contains("1672.44");
        if (c.startsWith("XBINNING")) binOk  = !c.contains('\'') && c.contains("2");
        if (c.startsWith("DATE-OBS")) dateOk = c.count('\'') == 2 && c.contains("2026-04-25T12");
        if (c.startsWith("END")) break;
    }
    NS_CHECK(focOk);
    NS_CHECK(binOk);
    NS_CHECK(dateOk);
}

NS_TEST(xisf_astrometric_solution_keeps_full_precision) {
    // PixInsight stores the reference point of an astrometric solution as two
    // F64Vector properties. libXISF 0.2.18 returns a vector as a string with
    // six significant digits (and a Float64 scalar with six decimals), which
    // moved the reference point of a real frame by 0.18" (0.22 px). The reader
    // must hand over the doubles that are in the file. The fixture
    // (tests/testdata/make_astrometry_fixture.py) holds that frame's values.
    io::LoadResult r = io::loadImage(QStringLiteral(NS_TESTDATA_DIR "/pi_astrometry.xisf"));
    NS_CHECK(r.ok);
    auto numbers = [&r](const char* id) {
        QString v = r.header.properties.value(QLatin1String(id)).toString();
        const int br = v.indexOf(QLatin1Char(']'));        // "[RxC] " prefix of a matrix
        if (v.startsWith(QLatin1Char('[')) && br > 0) v = v.mid(br + 1);
        v.remove(QLatin1Char('{'));                        // libXISF's own spelling
        v.remove(QLatin1Char('}'));
        std::vector<double> out;
        for (const QString& part : v.split(QLatin1Char(','), Qt::SkipEmptyParts))
            out.push_back(part.trimmed().toDouble());
        return out;
    };

    // Exactly the doubles of the file: nothing rounded on the way.
    const double rc[2] = { 55.248510357232, -35.280151534591 };
    const double ic[2] = { 4764.0176094776, 3176.0150481664 };
    const double m[4]  = { -3.402915075737069e-05, -2.095058658058297e-04,
                            2.094606468979949e-04, -3.406799546956813e-05 };
    const std::vector<double> vrc = numbers("AstrometricSolution:ReferenceCelestialCoordinates");
    const std::vector<double> vic = numbers("AstrometricSolution:ReferenceImageCoordinates");
    const std::vector<double> vm  = numbers("AstrometricSolution:LinearTransformationMatrix");
    NS_CHECK(vrc.size() == 2);
    NS_CHECK(vic.size() == 2);
    NS_CHECK(vm.size() == 4);
    if (vrc.size() == 2 && vic.size() == 2 && vm.size() == 4) {
        for (int i = 0; i < 2; ++i) NS_CHECK(vrc[i] == rc[i]);
        for (int i = 0; i < 2; ++i) NS_CHECK(vic[i] == ic[i]);
        for (int i = 0; i < 4; ++i) NS_CHECK(vm[i] == m[i]);
    }

    // A matrix stored as a plain attached block, read by our own scan.
    const double cpImage[6] = { 4701.2361450195, 3120.8823242188, 4835.9072265625,
                                3204.4411621094, 4760.1137695313, 3251.6572265625 };
    const std::vector<double> vcp = numbers("AstrometricSolution:ControlPoints:Image");
    NS_CHECK(vcp.size() == 6);
    for (std::size_t i = 0; i < vcp.size() && i < 6; ++i) NS_CHECK(vcp[i] == cpImage[i]);

    // A compressed block is libXISF's to decode: its bytes are not the values,
    // so our scan must leave it alone. A libXISF that does not return matrix
    // properties gives nothing here, which is also acceptable.
    const double cpCel[6] = { 55.263417129385, -35.291204873116, 55.239981540672,
                              -35.265873310944, 55.230127845563, -35.281940027718 };
    const std::vector<double> vcz = numbers("AstrometricSolution:ControlPoints:Celestial");
    NS_CHECK(vcz.empty() || vcz.size() == 6);
    for (std::size_t i = 0; i < vcz.size() && i < 6; ++i)
        NS_CHECK_NEAR(vcz[i], cpCel[i], 1e-4);

    // Scalars keep the text PixInsight wrote.
    auto scalar = [&r](const char* id) {
        return r.header.properties.value(QLatin1String(id)).toString().toDouble();
    };
    NS_CHECK(scalar("Observation:Center:RA") == 55.24850972191542);
    NS_CHECK(scalar("Observation:Center:Dec") == -35.28015117169696);
    NS_CHECK(scalar("PCL:AstrometricSolution:Grid:ProjectionToImage:Delta")
             == 0.0016910381763146735);

    // What it is for: the reference sky position falls on the reference
    // pixel (PixInsight image coordinates are half a pixel from ours). Six
    // digits put it 0.22 px away.
    const Wcs w = Wcs::fromHeader(r.header);
    NS_CHECK(w.valid());
    double x = 0, y = 0;
    NS_CHECK(w.skyToPixel(rc[0], rc[1], x, y));
    NS_CHECK_NEAR(x, ic[0] - 0.5, 1e-6);
    NS_CHECK_NEAR(y, ic[1] - 0.5, 1e-6);
}

NS_TEST(fits_synthesizes_cards_from_xisf_properties) {
    // PixInsight-native XISF: metadata as properties, no FITS keywords. The
    // FITS writer must synthesize the standard cards (with unit fixes:
    // FocalLength metres → FOCALLEN mm, timestamps lose the trailing Z).
    QTemporaryDir tmp;
    ImageData img = makePattern(8, 8, 1, 0.0f, 1.0f);
    ImageHeader h;                                    // no cards at all
    h.properties["Observation:Time:Start"] = "2025-12-27T00:45:46.943Z";
    h.properties["Instrument:Telescope:FocalLength"] = "2.040398";
    h.properties["Instrument:Sensor:XPixelSize"] = "7.52";
    h.properties["Instrument:ExposureTime"] = "300";
    h.properties["Instrument:Camera:Name"] = "ZWO ASI1600MM Pro";
    const QString path = tmp.path() + "/props.fits";
    NS_CHECK(io::saveImage(path, img, h).ok);
    io::LoadResult lr = io::loadImage(path);
    NS_CHECK(lr.ok);
    auto value = [&lr](const char* key) {
        for (const auto& c : lr.header.cards)
            if (c.key.compare(QLatin1String(key), Qt::CaseInsensitive) == 0)
                return c.value;
        return QString();
    };
    NS_CHECK(value("DATE-OBS").contains("2025-12-27T00:45:46.943"));
    NS_CHECK(!value("DATE-OBS").contains("Z"));
    NS_CHECK(std::fabs(value("FOCALLEN").remove('\'').toDouble() - 2040.398) < 0.01);
    NS_CHECK(std::fabs(value("XPIXSZ").remove('\'').toDouble() - 7.52) < 1e-6);
    NS_CHECK(std::fabs(value("EXPTIME").remove('\'').toDouble() - 300.0) < 1e-6);
    NS_CHECK(value("INSTRUME").contains("ASI1600MM"));
}

NS_TEST(tiff_large_image_reads_back) {
    // Regression: Qt 6's QImageReader allocation limit (128 MB default)
    // rejected big 16-bit TIFFs on READ that we ourselves had written —
    // 16-bit RGB decodes to 8 bytes/pixel, so ~16 Mpx tripped it while
    // Preview opened the same file happily. The reader must lift the limit.
    QTemporaryDir tmp;
    const int W = 6200, H = 6200;                  // 6200² × 8 B ≈ 307 MB decoded
    ImageData img(W, H, 3, SampleFormat::Float32, ColorSpace::RGB);
    for (int c = 0; c < 3; ++c) {
        float* p = img.plane<float>(c);
        for (std::size_t i = 0; i < img.samplesPerChannel(); ++i)
            p[i] = float((i * (c + 2)) % 1000) / 999.0f;
    }
    const QString path = tmp.path() + "/big.tiff";
    NS_CHECK(io::saveImage(path, img, {}).ok);
    io::LoadResult lr = io::loadImage(path);
    NS_CHECK(lr.ok);
    NS_CHECK(lr.image.width() == W && lr.image.height() == H &&
             lr.image.channels() == 3);
}

NS_TEST(tiff_roundtrip_16bit) {
    // 16-bit TIFF: quantization error bounded by 1/65535 of the range.
    QTemporaryDir tmp;
    ImageData img = makePattern(64, 48, 1, 0.0f, 1.0f);
    NS_CHECK(roundTripError(tmp.path(), "tiff", img, true) < 2.0 / 65535.0);
}

NS_TEST(image_cache_lru_staleness_and_budget) {
    // The decoded-image cache: hits return the inserted entry; a rewritten
    // file is NEVER served (mtime/size staleness); the byte budget evicts
    // least-recently-used first; budget 0 disables insertion.
    auto makeImg = [](int w, float fill) {
        ImageData img(w, w, 1, SampleFormat::Float32, ColorSpace::Gray);
        float* p = img.plane<float>(0);
        for (std::size_t i = 0; i < img.samplesPerChannel(); ++i) p[i] = fill;
        return img;
    };
    auto writeFile = [](const char* path, int n) {
        FILE* f = fopen(path, "wb");
        for (int i = 0; i < n; ++i) fputc('x', f);
        fclose(f);
    };
    writeFile("cachetest_a.bin", 100);
    writeFile("cachetest_b.bin", 100);

    ImageCache cache;
    const qint64 one = qint64(64) * 64 * sizeof(float);   // bytes of a 64x64 mono
    cache.setBudgetBytes(one + one / 2);                  // room for ONE entry

    ImageCache::Entry ea; ea.image = std::make_shared<const ImageData>(makeImg(64, 1.0f));
    ImageCache::Entry eb; eb.image = std::make_shared<const ImageData>(makeImg(64, 2.0f));
    cache.insert("A", "cachetest_a.bin", std::move(ea));
    NS_CHECK(cache.usedBytes() == one);
    auto hit = cache.get("A", "cachetest_a.bin");
    NS_CHECK(hit && hit->image->plane<float>(0)[0] == 1.0f);

    // B evicts A (budget fits one).
    cache.insert("B", "cachetest_b.bin", std::move(eb));
    NS_CHECK(cache.get("A", "cachetest_a.bin") == nullptr);
    hit = cache.get("B", "cachetest_b.bin");
    NS_CHECK(hit && hit->image->plane<float>(0)[0] == 2.0f);

    // Rewriting the file (different size) invalidates the entry.
    writeFile("cachetest_b.bin", 101);
    NS_CHECK(cache.get("B", "cachetest_b.bin") == nullptr);
    NS_CHECK(cache.usedBytes() == 0);

    // Budget 0: inserts are no-ops.
    cache.setBudgetBytes(0);
    ImageCache::Entry ec; ec.image = std::make_shared<const ImageData>(makeImg(64, 3.0f));
    cache.insert("C", "cachetest_a.bin", std::move(ec));
    NS_CHECK(cache.get("C", "cachetest_a.bin") == nullptr);
    remove("cachetest_a.bin");
    remove("cachetest_b.bin");
}

int main() { return nstest::runAll(); }

// XISF DisplayFunction parsing (PixInsight's saved STF). Attribute strings
// verbatim from a real SPCC-processed PI file.
NS_TEST(xisf_display_function_parse) {
    using astro::io::parseDisplayFunction;
    auto df = parseDisplayFunction(
        "0.00131768430583179:0.0004599035601131618:0.0006609923439100385:0.5",
        "0.00012832076754421:0.0003995629376731813:0.0003326047153677791:0",
        "1:1:1:1");
    NS_CHECK(df.valid);
    NS_CHECK(std::abs(df.m[0] - 0.00131768430583179) < 1e-15);
    NS_CHECK(std::abs(df.s[1] - 0.0003995629376731813) < 1e-15);
    NS_CHECK(df.h[2] == 1.0 && df.m[3] == 0.5);
    NS_CHECK(!parseDisplayFunction("0.5", "0:0:0", "1:1:1").valid);   // too few components
    NS_CHECK(!parseDisplayFunction("a:b:c", "0:0:0", "1:1:1").valid); // non-numeric
}

// Synthetic XISF fixtures (tests/testdata/make_df_fixtures.py) carry known
// DisplayFunction elements — the parse must surface them verbatim.
NS_TEST(xisf_display_function_parsed) {
    io::LoadResult r = io::loadImage(QStringLiteral(NS_TESTDATA_DIR "/df_unlinked.xisf"), {});
    NS_CHECK(r.ok);
    NS_CHECK(r.header.displayFn.valid);
    NS_CHECK(std::abs(r.header.displayFn.m[0] - 0.00132) < 1e-9);
    NS_CHECK(std::abs(r.header.displayFn.m[1] - 0.00046) < 1e-9);
    NS_CHECK(std::abs(r.header.displayFn.s[1] - 0.0004) < 1e-9);
    NS_CHECK(std::abs(r.header.displayFn.h[2] - 1.0) < 1e-12);

    io::LoadResult r2 = io::loadImage(QStringLiteral(NS_TESTDATA_DIR "/df_inrange.xisf"), {});
    NS_CHECK(r2.ok);
    NS_CHECK(r2.header.displayFn.valid);
    NS_CHECK(std::abs(r2.header.displayFn.h[0] - 0.0116) < 1e-9);
}
