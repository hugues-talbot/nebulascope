#include "core/Wcs.h"
#include <limits>
#include <QtMath>
#include <QRegularExpression>
#include <cmath>

namespace astro {

static bool numOf(const ImageHeader& h, const char* key, double& out) {
    QString v = h.valueOf(QLatin1String(key)).trimmed();
    if (v.startsWith('\'') && v.endsWith('\'') && v.size() >= 2)
        v = v.mid(1, v.size() - 2).trimmed();      // defensively unquote
    bool ok = false;
    const double d = v.toDouble(&ok);
    if (ok) out = d;
    return ok;
}

Wcs Wcs::fromFitsKeywords(const ImageHeader& h) {
    Wcs w;

    // Projection: accept RA---TAN (and TAN-SIP / TPV, whose linear part is what
    // we parse). Anything else (SIN, ARC, ...) is rejected rather than misread.
    const QString ctype1 = h.valueOf(QStringLiteral("CTYPE1")).toUpper();
    if (!ctype1.contains(QLatin1String("RA")) || !ctype1.contains(QLatin1String("TAN")))
        return w;

    if (!numOf(h, "CRVAL1", w.m_crval1) || !numOf(h, "CRVAL2", w.m_crval2) ||
        !numOf(h, "CRPIX1", w.m_crpix1) || !numOf(h, "CRPIX2", w.m_crpix2))
        return w;

    // Linear transform, in order of preference:
    //   1. CD matrix        (PixInsight, astrometry.net)
    //   2. PC matrix × CDELT
    //   3. CDELT + CROTA2   (legacy)
    if (numOf(h, "CD1_1", w.m_cd11)) {
        numOf(h, "CD1_2", w.m_cd12);
        numOf(h, "CD2_1", w.m_cd21);
        if (!numOf(h, "CD2_2", w.m_cd22)) return w;
    } else {
        double cdelt1 = 0, cdelt2 = 0;
        if (!numOf(h, "CDELT1", cdelt1) || !numOf(h, "CDELT2", cdelt2)) return w;
        double pc11 = 1, pc12 = 0, pc21 = 0, pc22 = 1;
        if (numOf(h, "PC1_1", pc11)) {
            numOf(h, "PC1_2", pc12);
            numOf(h, "PC2_1", pc21);
            numOf(h, "PC2_2", pc22);
        } else {
            double crota2 = 0;
            numOf(h, "CROTA2", crota2);
            const double cr = std::cos(qDegreesToRadians(crota2));
            const double sr = std::sin(qDegreesToRadians(crota2));
            pc11 = cr; pc12 = -sr; pc21 = sr; pc22 = cr;
        }
        w.m_cd11 = cdelt1 * pc11; w.m_cd12 = cdelt1 * pc12;
        w.m_cd21 = cdelt2 * pc21; w.m_cd22 = cdelt2 * pc22;
    }

    if (std::fabs(w.m_cd11 * w.m_cd22 - w.m_cd12 * w.m_cd21) < 1e-20) return w;
    w.m_valid = true;
    return w;
}

// PixInsight XISF: astrometric-solution typed properties, surfaced by the
// XISF reader's XML-header scan. Vectors arrive serialized as "a, b" and
// matrices as "[2×2] a, b, c, d" — parse those strings.
static bool propVec(const ImageHeader& h, const QString& id, int n, double* out) {
    QString v = h.properties.value(id).toString();
    if (v.isEmpty()) return false;
    if (v.startsWith(QLatin1Char('['))) {          // strip "[R×C] " dimension prefix
        const int br = v.indexOf(QLatin1Char(']'));
        if (br < 0) return false;
        v = v.mid(br + 1);
    }
    // libXISF serializes vectors as {a,b} and matrices as {{a,b},{c,d}} — strip
    // the braces so both spellings (and our XML-scan "a, b" form) parse alike.
    v.remove(QLatin1Char('{'));
    v.remove(QLatin1Char('}'));
    const QStringList parts = v.split(QLatin1Char(','), Qt::SkipEmptyParts);
    if (parts.size() < n) return false;
    for (int i = 0; i < n; ++i) {
        bool ok = false;
        out[i] = parts.at(i).trimmed().toDouble(&ok);
        if (!ok) return false;
    }
    return true;
}

// The first layer of a solution (projection, reference point, linear matrix)
// under one property namespace. `found` says whether the namespace holds a
// solution at all, valid for us or not.
static bool solutionLayer(const ImageHeader& h, const QString& ns, bool& found,
                          double rc[2], double ic[2], double m[4]) {
    found = h.properties.contains(ns + QLatin1String("ReferenceCelestialCoordinates"));
    if (!found) return false;
    // Only the gnomonic (TAN) projection is handled; PI names it explicitly.
    const QString proj = h.properties.value(ns + QLatin1String("ProjectionSystem")).toString();
    if (!proj.isEmpty() && !proj.contains(QLatin1String("Gnomonic"), Qt::CaseInsensitive))
        return false;
    return propVec(h, ns + QLatin1String("ReferenceCelestialCoordinates"), 2, rc) &&
           propVec(h, ns + QLatin1String("ReferenceImageCoordinates"),     2, ic) &&
           propVec(h, ns + QLatin1String("LinearTransformationMatrix"),    4, m);
}

Wcs Wcs::fromPclProperties(const ImageHeader& h) {
    Wcs w;
    // The standard namespace first: PixInsight 1.9.6 and later write
    // AstrometricSolution:* (XISF specification, Revision 1) and no WCS
    // keywords. Earlier versions wrote the same quantities under
    // PCL:AstrometricSolution:*. A solution in the standard namespace is
    // self-sufficient by specification, so when one is there and we cannot
    // use it, the older namespace is not consulted in its place.
    double rc[2], ic[2], m[4];
    bool found = false;
    if (!solutionLayer(h, QStringLiteral("AstrometricSolution:"), found, rc, ic, m)) {
        if (found) return w;
        if (!solutionLayer(h, QStringLiteral("PCL:AstrometricSolution:"), found, rc, ic, m))
            return w;
    }

    w.m_crval1 = rc[0]; w.m_crval2 = rc[1];        // degrees
    // PixInsight image coordinates are continuous, with the origin at the
    // top-left CORNER of the first pixel: pixel (i, j) covers [i, i+1) x
    // [j, j+1) and its centre is at (i + 0.5, j + 0.5) (XISF specification,
    // "Coordinate Systems"; PCL converts with x_image = x_FITS - 0.5 in
    // AstrometricMetadata::ComputeWCSKeywords). Our pixel coordinates have
    // the centre of pixel (i, j) at (i, j), and m_crpix is the FITS one
    // (1-based, the centre of the first pixel at 1), so the reference is
    // ic + 0.5: the CRPIX1 that PixInsight itself wrote. Rows keep our
    // top-down order, so the second axis takes the same offset. Measured on a
    // PixInsight 1.9.6 file (docs/DECISIONS.md, 2026-12-31): its control
    // points lie 0.500 px from the star centroids in our coordinates.
    w.m_crpix1 = ic[0] + 0.5;
    w.m_crpix2 = ic[1] + 0.5;
    w.m_cd11 = m[0]; w.m_cd12 = m[1];              // row-major 2×2, deg/pixel
    w.m_cd21 = m[2]; w.m_cd22 = m[3];
    if (std::fabs(w.m_cd11 * w.m_cd22 - w.m_cd12 * w.m_cd21) < 1e-20) return w;
    w.m_valid = true;
    return w;
}

Wcs Wcs::cropped(int x0, int y0) const {
    Wcs w = *this;
    if (!w.m_valid) return w;
    w.m_crpix1 -= x0;                    // CRPIX is 1-based but a crop is a
    w.m_crpix2 -= y0;                    // pure offset — the base cancels out
    return w;
}

void Wcs::appendFitsCards(ImageHeader& h) const {
    if (!m_valid) return;
    auto num = [&h](const char* k, double v, const char* c) {
        h.cards.push_back({ QLatin1String(k), QString::number(v, 'g', 16),
                            QLatin1String(c) });
    };
    h.cards.push_back({ QStringLiteral("CTYPE1"), QStringLiteral("'RA---TAN'"),
                        QStringLiteral("Gnomonic projection") });
    h.cards.push_back({ QStringLiteral("CTYPE2"), QStringLiteral("'DEC--TAN'"),
                        QStringLiteral("Gnomonic projection") });
    num("CRVAL1", m_crval1, "RA at reference pixel (deg)");
    num("CRVAL2", m_crval2, "Dec at reference pixel (deg)");
    num("CRPIX1", m_crpix1, "Reference pixel X (1-based)");
    num("CRPIX2", m_crpix2, "Reference pixel Y (1-based)");
    num("CD1_1", m_cd11, "Transformation matrix (deg/px)");
    num("CD1_2", m_cd12, "Transformation matrix (deg/px)");
    num("CD2_1", m_cd21, "Transformation matrix (deg/px)");
    num("CD2_2", m_cd22, "Transformation matrix (deg/px)");
}

Wcs Wcs::fromHeader(const ImageHeader& h) {
    // FITS WCS keywords first (both containers can carry them); fall back to
    // PixInsight's structured astrometric-solution properties (XISF).
    Wcs w = fromFitsKeywords(h);
    if (!w.valid()) w = fromPclProperties(h);
    return w;
}

bool Wcs::pixelToSky(double x, double y, double& raDeg, double& decDeg) const {
    if (!m_valid) return false;
    // FITS pixels are 1-based with the reference at the pixel CENTRE.
    const double dx = (x + 1.0) - m_crpix1;
    const double dy = (y + 1.0) - m_crpix2;

    // Intermediate world coordinates (gnomonic tangent-plane offsets), radians.
    const double xi  = qDegreesToRadians(m_cd11 * dx + m_cd12 * dy);
    const double eta = qDegreesToRadians(m_cd21 * dx + m_cd22 * dy);

    const double ra0  = qDegreesToRadians(m_crval1);
    const double dec0 = qDegreesToRadians(m_crval2);
    const double cosd = std::cos(dec0), sind = std::sin(dec0);

    // Inverse gnomonic projection.
    const double denom = cosd - eta * sind;
    const double ra  = ra0 + std::atan2(xi, denom);
    const double dec = std::atan2(sind + eta * cosd,
                                  std::sqrt(xi * xi + denom * denom));

    raDeg = qRadiansToDegrees(ra);
    while (raDeg < 0)     raDeg += 360.0;
    while (raDeg >= 360)  raDeg -= 360.0;
    decDeg = qRadiansToDegrees(dec);
    return true;
}

bool Wcs::skyToPixel(double raDeg, double decDeg, double& x, double& y) const {
    if (!m_valid) return false;
    const double ra   = qDegreesToRadians(raDeg);
    const double dec  = qDegreesToRadians(decDeg);
    const double ra0  = qDegreesToRadians(m_crval1);
    const double dec0 = qDegreesToRadians(m_crval2);
    const double cosd = std::cos(dec0), sind = std::sin(dec0);
    const double dra  = ra - ra0;

    // Forward gnomonic projection to tangent-plane offsets (radians).
    const double cosc = sind * std::sin(dec) + cosd * std::cos(dec) * std::cos(dra);
    if (cosc <= 1e-9) return false;                       // far hemisphere
    const double xi  = std::cos(dec) * std::sin(dra) / cosc;
    const double eta = (cosd * std::sin(dec) - sind * std::cos(dec) * std::cos(dra)) / cosc;

    // Invert the 2×2 CD matrix (degrees/pixel).
    const double det = m_cd11 * m_cd22 - m_cd12 * m_cd21;
    if (std::fabs(det) < 1e-20) return false;
    const double xiD = qRadiansToDegrees(xi), etaD = qRadiansToDegrees(eta);
    const double dx = ( m_cd22 * xiD - m_cd12 * etaD) / det;
    const double dy = (-m_cd21 * xiD + m_cd11 * etaD) / det;
    x = m_crpix1 + dx - 1.0;                              // back to 0-based
    y = m_crpix2 + dy - 1.0;
    return true;
}

Wcs Wcs::transformed(PixelXform op, int w, int h) const {
    Wcs t = *this;
    if (!m_valid) return t;
    // 0-based reference pixel.
    const double cx = m_crpix1 - 1.0, cy = m_crpix2 - 1.0;
    double nx = cx, ny = cy;
    // CD' = CD · J, where J = d(old pixel)/d(new pixel).
    switch (op) {
        case PixelXform::RotCW:                       // x' = (h-1)-y, y' = x
            nx = (h - 1) - cy; ny = cx;
            t.m_cd11 = -m_cd12; t.m_cd12 = m_cd11;    // J = [[0,1],[-1,0]]
            t.m_cd21 = -m_cd22; t.m_cd22 = m_cd21;
            break;
        case PixelXform::RotCCW:                      // x' = y, y' = (w-1)-x
            nx = cy; ny = (w - 1) - cx;
            t.m_cd11 = m_cd12;  t.m_cd12 = -m_cd11;   // J = [[0,-1],[1,0]]
            t.m_cd21 = m_cd22;  t.m_cd22 = -m_cd21;
            break;
        case PixelXform::FlipH:                       // x' = (w-1)-x
            nx = (w - 1) - cx;
            t.m_cd11 = -m_cd11; t.m_cd21 = -m_cd21;   // J = [[-1,0],[0,1]]
            break;
        case PixelXform::FlipV:                       // y' = (h-1)-y
            ny = (h - 1) - cy;
            t.m_cd12 = -m_cd12; t.m_cd22 = -m_cd22;   // J = [[1,0],[0,-1]]
            break;
    }
    t.m_crpix1 = nx + 1.0;
    t.m_crpix2 = ny + 1.0;
    return t;
}

Wcs Wcs::rotated(double angleDeg, int w, int h, int newW, int newH) const {
    Wcs t = *this;
    if (!m_valid) return t;
    const double th = angleDeg * M_PI / 180.0;
    const double c = std::cos(th), s = std::sin(th);
    const double cox = (w - 1) / 2.0,     coy = (h - 1) / 2.0;
    const double cnx = (newW - 1) / 2.0,  cny = (newH - 1) / 2.0;
    // Reference pixel follows the forward map p' = M(p - cOld) + cNew.
    const double px = (m_crpix1 - 1.0) - cox, py = (m_crpix2 - 1.0) - coy;
    t.m_crpix1 = ( c * px + s * py) + cnx + 1.0;
    t.m_crpix2 = (-s * px + c * py) + cny + 1.0;
    // CD' = CD · J with J = d(old)/d(new) = M^T = [[c,-s],[s,c]].
    t.m_cd11 =  m_cd11 * c + m_cd12 * s;
    t.m_cd12 = -m_cd11 * s + m_cd12 * c;
    t.m_cd21 =  m_cd21 * c + m_cd22 * s;
    t.m_cd22 = -m_cd21 * s + m_cd22 * c;
    return t;
}

double Wcs::pixelScaleArcsec() const {
    if (!m_valid) return 0.0;
    return std::sqrt(std::fabs(m_cd11 * m_cd22 - m_cd12 * m_cd21)) * 3600.0;
}

double Wcs::rotationDeg() const {
    if (!m_valid) return 0.0;
    return qRadiansToDegrees(std::atan2(m_cd21, m_cd11));
}

bool Wcs::mirroredOnScreen() const {
    return m_valid && (m_cd11 * m_cd22 - m_cd12 * m_cd21) < 0.0;
}

double Wcs::northUpDelta(int w, int h) const {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    if (!m_valid || w < 1 || h < 1) return nan;
    // Screen direction of celestial north at the frame centre; the rotation
    // that sends it to "up" (screen angle -90 deg, visual-CCW positive) is
    // phi + 90.
    const double cx = (w - 1) / 2.0, cy = (h - 1) / 2.0;
    double ra = 0, dec = 0, nx = 0, ny = 0;
    if (!pixelToSky(cx, cy, ra, dec)) return nan;
    const bool south = dec > 89.0;                   // sample away from the pole
    const double dd = south ? -1.0 / 60.0 : 1.0 / 60.0;
    if (!skyToPixel(ra, dec + dd, nx, ny)) return nan;
    double phi = qRadiansToDegrees(std::atan2(ny - cy, nx - cx));
    if (south) phi += 180.0;
    double rel = phi + 90.0;
    while (rel > 180.0) rel -= 360.0;
    while (rel <= -180.0) rel += 360.0;
    return rel;
}

Wcs::SkyOrientPlan Wcs::skyOrientPlan(int w, int h, bool exact) const {
    SkyOrientPlan plan;
    double rel = northUpDelta(w, h);
    if (!std::isfinite(rel)) return plan;
    Wcs cur = *this;
    auto apply = [&](PixelXform op) {
        cur = cur.transformed(op, w, h);
        if (op == PixelXform::RotCW || op == PixelXform::RotCCW) std::swap(w, h);
        plan.ops.push_back(op);
        rel = cur.northUpDelta(w, h);
    };
    if (cur.mirroredOnScreen())
        // Either flip restores the parity; they differ by a half turn (a
        // horizontal flip turns the needed rotation r into -r, a vertical
        // one into 180 - r). Take the one that leaves less to rotate.
        apply(std::fabs(rel) <= 90.0 ? PixelXform::FlipH : PixelXform::FlipV);
    // Quarter turns until north is within 45 degrees of up. The direction
    // is chosen by trial, not by a sign convention: whichever turn brings
    // north closer.
    for (int guard = 0; guard < 3 && std::isfinite(rel) && std::fabs(rel) > 45.0; ++guard) {
        const double a = cur.transformed(PixelXform::RotCW, w, h).northUpDelta(h, w);
        const double b = cur.transformed(PixelXform::RotCCW, w, h).northUpDelta(h, w);
        apply(std::fabs(a) < std::fabs(b) ? PixelXform::RotCW : PixelXform::RotCCW);
    }
    if (exact && std::isfinite(rel) && std::fabs(rel) >= 0.01) plan.rotateDeg = rel;
    return plan;
}

QString Wcs::formatRa(double raDeg) {
    double hours = raDeg / 15.0;
    int hh = int(hours);
    double mf = (hours - hh) * 60.0;
    int mm = int(mf);
    double ss = (mf - mm) * 60.0;
    if (ss >= 59.995) { ss = 0; if (++mm == 60) { mm = 0; hh = (hh + 1) % 24; } }
    return QStringLiteral("%1:%2:%3")
        .arg(hh, 2, 10, QLatin1Char('0'))
        .arg(mm, 2, 10, QLatin1Char('0'))
        .arg(ss, 5, 'f', 2, QLatin1Char('0'));
}

QString Wcs::formatDec(double decDeg) {
    const QChar sign = decDeg < 0 ? QLatin1Char('-') : QLatin1Char('+');
    double a = std::fabs(decDeg);
    int dd = int(a);
    double mf = (a - dd) * 60.0;
    int mm = int(mf);
    double ss = (mf - mm) * 60.0;
    if (ss >= 59.95) { ss = 0; if (++mm == 60) { mm = 0; ++dd; } }
    return QStringLiteral("%1%2\u00b0%3\u2032%4\u2033")
        .arg(sign)
        .arg(dd, 2, 10, QLatin1Char('0'))
        .arg(mm, 2, 10, QLatin1Char('0'))
        .arg(ss, 4, 'f', 1, QLatin1Char('0'));
}

// "13 29 52.70" / "13:29:52.7" → degrees (factor 15 for RA hours). Sign-aware.
static bool parseSexagesimal(QString s, double factor, double& outDeg) {
    s = s.trimmed();
    if (s.startsWith('\'') && s.endsWith('\'') && s.size() >= 2) s = s.mid(1, s.size() - 2).trimmed();
    if (s.isEmpty()) return false;
    double sign = 1.0;
    if (s.startsWith('-')) { sign = -1.0; s.remove(0, 1); }
    else if (s.startsWith('+')) s.remove(0, 1);
    const QStringList parts = s.split(QRegularExpression(QStringLiteral("[\\s:]+")), Qt::SkipEmptyParts);
    if (parts.isEmpty()) return false;
    bool ok = false;
    double val = 0, div = 1;
    for (const QString& p : parts) {
        const double x = p.toDouble(&ok);
        if (!ok) return false;
        val += x / div;
        div *= 60.0;
    }
    outDeg = sign * val * factor;
    return true;
}

bool Wcs::parsePointing(const ImageHeader& h, double& raDeg, double& decDeg) {
    // Preferred: RA/DEC as decimal degrees (NINA, SGP, many drivers).
    double ra = 0, dec = 0;
    if (numOf(h, "RA", ra) && numOf(h, "DEC", dec)) { raDeg = ra; decDeg = dec; return true; }
    // Sexagesimal variants: RA/DEC or OBJCTRA/OBJCTDEC as "HH MM SS" / "±DD MM SS".
    const QString raS  = !h.valueOf(QStringLiteral("OBJCTRA")).isEmpty()
                             ? h.valueOf(QStringLiteral("OBJCTRA"))  : h.valueOf(QStringLiteral("RA"));
    const QString decS = !h.valueOf(QStringLiteral("OBJCTDEC")).isEmpty()
                             ? h.valueOf(QStringLiteral("OBJCTDEC")) : h.valueOf(QStringLiteral("DEC"));
    if (raS.isEmpty() || decS.isEmpty()) return false;
    return parseSexagesimal(raS, 15.0, raDeg) && parseSexagesimal(decS, 1.0, decDeg);
}

QString Wcs::summary() const {
    if (!m_valid) return {};
    double ra = 0, dec = 0;
    pixelToSky(m_crpix1 - 1.0, m_crpix2 - 1.0, ra, dec);   // reference pixel centre
    return QStringLiteral("%1\u2033/px \u00b7 rotation %2\u00b0 \u00b7 TAN \u00b7 ref %3 %4%5")
        .arg(pixelScaleArcsec(), 0, 'f', 2)
        .arg(rotationDeg(), 0, 'f', 1)
        .arg(formatRa(ra), formatDec(dec))
        .arg(mirroredOnScreen() ? QStringLiteral(" \u00b7 shown mirrored (Image \u25b8 Orient to Sky)")
                                : QString());
}

} // namespace astro
