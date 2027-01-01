// WCS tests: TAN projection round-trips, keyword fallbacks, the PCL property
// path, transform rebasing, formatting and pointing parse — the astrometry
// behind the hover readout and grid overlay.
#include "nstest.h"
#include "core/Wcs.h"
#include "core/ImageHeader.h"
#include <cmath>

using namespace astro;

static void addNum(ImageHeader& h, const char* k, double v) {
    h.cards.push_back({ QString::fromLatin1(k), QString::number(v, 'g', 15), QString() });
}

// North-up TAN solution: scale arcsec/px, reference pixel (1-based) at (px,py).
static ImageHeader tanHeader(double ra0, double dec0, double px, double py,
                             double scaleArcsec) {
    const double s = scaleArcsec / 3600.0;
    ImageHeader h;
    h.cards.push_back({ "CTYPE1", "'RA---TAN'", QString() });
    h.cards.push_back({ "CTYPE2", "'DEC--TAN'", QString() });
    addNum(h, "CRVAL1", ra0); addNum(h, "CRVAL2", dec0);
    addNum(h, "CRPIX1", px);  addNum(h, "CRPIX2", py);
    addNum(h, "CD1_1", -s); addNum(h, "CD1_2", 0.0);
    addNum(h, "CD2_1", 0.0); addNum(h, "CD2_2", s);
    return h;
}

NS_TEST(wcs_reference_pixel_is_crval) {
    Wcs w = Wcs::fromHeader(tanHeader(180.0, 45.0, 512.0, 384.0, 1.5));
    NS_CHECK(w.valid());
    double ra = 0, dec = 0;
    // CRPIX is 1-based; the API takes 0-based pixels.
    NS_CHECK(w.pixelToSky(511.0, 383.0, ra, dec));
    NS_CHECK_NEAR(ra, 180.0, 1e-9);
    NS_CHECK_NEAR(dec, 45.0, 1e-9);
    NS_CHECK_NEAR(w.pixelScaleArcsec(), 1.5, 1e-6);
}

NS_TEST(wcs_sky_pixel_roundtrip) {
    Wcs w = Wcs::fromHeader(tanHeader(10.0, -30.0, 100.0, 200.0, 2.0));
    NS_CHECK(w.valid());
    for (double x : { 0.0, 57.0, 511.5, 1023.0 })
        for (double y : { 0.0, 33.0, 767.9 }) {
            double ra, dec, bx, by;
            NS_CHECK(w.pixelToSky(x, y, ra, dec));
            NS_CHECK(w.skyToPixel(ra, dec, bx, by));
            NS_CHECK_NEAR(bx, x, 1e-6);
            NS_CHECK_NEAR(by, y, 1e-6);
        }
}

NS_TEST(wcs_rejects_non_tan_and_garbage) {
    ImageHeader h = tanHeader(180, 45, 1, 1, 1.0);
    h.cards[0].value = "'RA---SIN'";                  // orthographic: refuse
    NS_CHECK(!Wcs::fromHeader(h).valid());
    NS_CHECK(!Wcs::fromHeader(ImageHeader{}).valid());
    ImageHeader d = tanHeader(180, 45, 1, 1, 1.0);    // degenerate CD matrix
    d.cards[6].value = "0"; d.cards[9].value = "0";   // CD1_1 = CD2_2 = 0
    NS_CHECK(!Wcs::fromHeader(d).valid());
}

NS_TEST(wcs_cdelt_crota_fallback) {
    // Legacy CDELT+CROTA2 spelling must give a valid, round-tripping solution.
    ImageHeader h;
    h.cards.push_back({ "CTYPE1", "RA---TAN", QString() });
    addNum(h, "CRVAL1", 83.8); addNum(h, "CRVAL2", -5.4);   // M42
    addNum(h, "CRPIX1", 320.0); addNum(h, "CRPIX2", 240.0);
    addNum(h, "CDELT1", -2.5 / 3600.0); addNum(h, "CDELT2", 2.5 / 3600.0);
    addNum(h, "CROTA2", 33.0);
    Wcs w = Wcs::fromHeader(h);
    NS_CHECK(w.valid());
    NS_CHECK_NEAR(w.pixelScaleArcsec(), 2.5, 1e-6);
    double ra, dec, bx, by;
    NS_CHECK(w.pixelToSky(10.0, 20.0, ra, dec));
    NS_CHECK(w.skyToPixel(ra, dec, bx, by));
    NS_CHECK_NEAR(bx, 10.0, 1e-6);
    NS_CHECK_NEAR(by, 20.0, 1e-6);
}

NS_TEST(wcs_pcl_properties_match_fits_keywords) {
    // The same solution through both parsers must agree. PixInsight's image
    // coordinates have their origin at the top-left CORNER of the first
    // pixel, whose centre is at (0.5, 0.5); FITS puts that centre at (1, 1).
    // So CRPIX = image coordinate + 0.5, as PixInsight itself writes it.
    const double s = 1.2 / 3600.0;
    ImageHeader fits = tanHeader(210.5, 54.3, 400.5, 300.5, 1.2);
    ImageHeader pcl;
    pcl.properties["PCL:AstrometricSolution:ProjectionSystem"] = "Gnomonic";
    pcl.properties["PCL:AstrometricSolution:ReferenceCelestialCoordinates"] = "210.5, 54.3";
    pcl.properties["PCL:AstrometricSolution:ReferenceImageCoordinates"] = "400.0, 300.0";
    pcl.properties["PCL:AstrometricSolution:LinearTransformationMatrix"] =
        QStringLiteral("[2×2] %1, 0, 0, %2").arg(-s, 0, 'g', 15).arg(s, 0, 'g', 15);
    Wcs a = Wcs::fromHeader(fits), b = Wcs::fromHeader(pcl);
    NS_CHECK(a.valid() && b.valid());
    double ra1, dec1, ra2, dec2;
    NS_CHECK(a.pixelToSky(123.0, 456.0, ra1, dec1));
    NS_CHECK(b.pixelToSky(123.0, 456.0, ra2, dec2));
    NS_CHECK_NEAR(ra1, ra2, 1e-9);
    NS_CHECK_NEAR(dec1, dec2, 1e-9);
}

NS_TEST(wcs_standard_solution_namespace) {
    // PixInsight 1.9.6 writes AstrometricSolution:* (XISF specification,
    // Revision 1) and no WCS keywords: the same solution as under the older
    // PCL: namespace must come out, and the standard namespace wins when a
    // file carries both.
    const double s = 1.2 / 3600.0;
    const QString mat = QStringLiteral("[2×2] %1, 0, 0, %2").arg(-s, 0, 'g', 15).arg(s, 0, 'g', 15);
    ImageHeader fits = tanHeader(210.5, 54.3, 400.5, 300.5, 1.2);
    ImageHeader std1;
    std1.properties["AstrometricSolution:Version"] = "1.0";
    std1.properties["AstrometricSolution:ProjectionSystem"] = "Gnomonic";
    std1.properties["AstrometricSolution:ReferenceCelestialCoordinates"] = "210.5, 54.3";
    std1.properties["AstrometricSolution:ReferenceImageCoordinates"] = "400.0, 300.0";
    std1.properties["AstrometricSolution:LinearTransformationMatrix"] = mat;
    Wcs a = Wcs::fromHeader(fits), b = Wcs::fromHeader(std1);
    NS_CHECK(a.valid() && b.valid());
    double ra1, dec1, ra2, dec2;
    NS_CHECK(a.pixelToSky(123.0, 456.0, ra1, dec1));
    NS_CHECK(b.pixelToSky(123.0, 456.0, ra2, dec2));
    NS_CHECK_NEAR(ra1, ra2, 1e-9);
    NS_CHECK_NEAR(dec1, dec2, 1e-9);

    // Both namespaces, with different reference points: the standard one is used.
    ImageHeader both = std1;
    both.properties["PCL:AstrometricSolution:ProjectionSystem"] = "Gnomonic";
    both.properties["PCL:AstrometricSolution:ReferenceCelestialCoordinates"] = "10.0, -20.0";
    both.properties["PCL:AstrometricSolution:ReferenceImageCoordinates"] = "400.0, 300.0";
    both.properties["PCL:AstrometricSolution:LinearTransformationMatrix"] = mat;
    Wcs c = Wcs::fromHeader(both);
    NS_CHECK(c.valid());
    NS_CHECK(c.pixelToSky(123.0, 456.0, ra2, dec2));
    NS_CHECK_NEAR(ra1, ra2, 1e-9);
    NS_CHECK_NEAR(dec1, dec2, 1e-9);

    // A standard solution in a projection we do not handle makes the solution
    // unavailable: the older namespace is not used in its place.
    both.properties["AstrometricSolution:ProjectionSystem"] = "Stereographic";
    NS_CHECK(!Wcs::fromHeader(both).valid());
}

NS_TEST(wcs_pixinsight_coordinates_are_corner_based) {
    // By definition: a solution whose reference point is the geometric
    // centre of a W x H image, PixInsight coordinates (W/2, H/2), has its
    // reference at pixel coordinates ((W-1)/2, (H-1)/2) here, where the
    // centre of pixel (i, j) is at (i, j).
    {
        ImageHeader h;
        h.properties["AstrometricSolution:ProjectionSystem"] = "Gnomonic";
        h.properties["AstrometricSolution:ReferenceCelestialCoordinates"] = "55.25, -35.28";
        h.properties["AstrometricSolution:ReferenceImageCoordinates"] = "4764, 3176";
        h.properties["AstrometricSolution:LinearTransformationMatrix"] =
            "[2×2] -3.4e-05, -2.095e-04, 2.095e-04, -3.4e-05";
        Wcs w = Wcs::fromHeader(h);
        NS_CHECK(w.valid());
        double x = 0, y = 0;
        NS_CHECK(w.skyToPixel(55.25, -35.28, x, y));
        NS_CHECK_NEAR(x, (9528 - 1) / 2.0, 1e-6);
        NS_CHECK_NEAR(y, (6352 - 1) / 2.0, 1e-6);
    }

    // Measured: the linear layer of the solution of a 9528 x 6352 image
    // written by PixInsight 1.9.6 (ImageSolver 6.7.1, 0.764 arcsec/px), and
    // the 17 unsaturated stars among its control points within 300 px of the
    // reference point. Columns: the centroid of the star in the pixel data
    // (Gaussian fit, sample (i, j) taken at (i, j)), then the catalogue
    // position stored with the control point. The same stars' PixInsight
    // coordinates are these centroids plus (0.50, 0.50). Over the whole
    // image (2184 stars) the difference is 0.500 and 0.499 px with a
    // scatter of 0.005 px. The linear layer alone follows the stars to
    // about 0.15 px rms this close to the reference point, so the mean
    // residual tells the two conventions apart: (-0.03, -0.05) px with
    // the half-pixel offset, (+0.47, +0.45) px with a whole one.
    ImageHeader h;
    h.properties["AstrometricSolution:Version"] = "1.0";
    h.properties["AstrometricSolution:ProjectionSystem"] = "Gnomonic";
    h.properties["AstrometricSolution:ReferenceCelestialCoordinates"] =
        "55.248510357232, -35.280151534591";
    h.properties["AstrometricSolution:ReferenceImageCoordinates"] =
        "4764.0176094776, 3176.0150481664";
    h.properties["AstrometricSolution:LinearTransformationMatrix"] =
        "[2×2] -3.402915075737069e-05, -2.095058658058297e-04, "
        "2.094606468979949e-04, -3.406799546956813e-05";
    Wcs w = Wcs::fromHeader(h);
    NS_CHECK(w.valid());
    static const double stars[][4] = {
        { 4514.131, 3038.059, 55.29424164, -35.32775005 },
        { 4544.906, 3109.471, 55.27460995, -35.32373732 },
        { 4861.899, 3130.454, 55.25597200, -35.25797777 },
        { 4801.665, 3337.149, 55.20538845, -35.27764910 },
        { 4651.186, 2968.207, 55.30645864, -35.29661784 },
        { 4950.038, 3316.027, 55.20463881, -35.24581479 },
        { 4860.469, 3060.391, 55.27402487, -35.25588507 },
        { 4700.532, 2914.550, 55.31817440, -35.28444062 },
        { 4647.597, 3288.358, 55.22434602, -35.30829844 },
        { 4925.686, 2972.642, 55.29383011, -35.23921163 },
        { 4845.665, 2981.440, 55.29491521, -35.25629670 },
        { 4667.661, 3185.692, 55.24989264, -35.30059731 },
        { 4716.208, 3130.539, 55.26203493, -35.28853696 },
        { 4679.114, 2955.290, 55.30860177, -35.29032219 },
        { 4696.549, 2978.000, 55.30204372, -35.28744688 },
        { 4512.207, 3199.112, 55.25293587, -35.33365305 },
        { 4577.264, 3050.478, 55.28841392, -35.31493344 },
    };
    const int n = int(sizeof stars / sizeof stars[0]);
    double mx = 0, my = 0;
    for (const auto& s : stars) {
        double x = 0, y = 0;
        NS_CHECK(w.skyToPixel(s[2], s[3], x, y));
        NS_CHECK(std::fabs(x - s[0]) < 0.4 && std::fabs(y - s[1]) < 0.4);
        mx += (x - s[0]) / n;
        my += (y - s[1]) / n;
    }
    NS_CHECK(std::fabs(mx) < 0.15);     // 0.47 with the old whole-pixel offset
    NS_CHECK(std::fabs(my) < 0.15);     // 0.45
}

NS_TEST(wcs_transform_inverses) {
    // RotCW∘RotCCW and FlipH∘FlipH must restore the original sky mapping.
    const int W = 640, H = 480;
    Wcs w = Wcs::fromHeader(tanHeader(11.1, 22.2, 100.0, 120.0, 1.0));
    Wcs back1 = w.transformed(Wcs::PixelXform::RotCW, W, H)
                 .transformed(Wcs::PixelXform::RotCCW, H, W);
    Wcs back2 = w.transformed(Wcs::PixelXform::FlipH, W, H)
                 .transformed(Wcs::PixelXform::FlipH, W, H);
    for (const Wcs* b : { &back1, &back2 }) {
        NS_CHECK(b->valid());
        double ra, dec, r2, d2;
        NS_CHECK(w.pixelToSky(50.0, 60.0, ra, dec));
        NS_CHECK(b->pixelToSky(50.0, 60.0, r2, d2));
        NS_CHECK_NEAR(ra, r2, 1e-9);
        NS_CHECK_NEAR(dec, d2, 1e-9);
    }
    // A transform must not change the pixel scale.
    NS_CHECK_NEAR(w.transformed(Wcs::PixelXform::RotCW, W, H).pixelScaleArcsec(),
                  w.pixelScaleArcsec(), 1e-9);
}

NS_TEST(wcs_arbitrary_rotation_keeps_centre) {
    // rotated() spins about the image centre onto an expanded canvas: the sky
    // coordinate at the centre must be unchanged.
    const int W = 200, H = 100, NW = 220, NH = 180;
    Wcs w = Wcs::fromHeader(tanHeader(150.0, 2.5, 90.0, 40.0, 1.0));
    Wcs r = w.rotated(37.0, W, H, NW, NH);
    NS_CHECK(r.valid());
    double ra1, dec1, ra2, dec2;
    NS_CHECK(w.pixelToSky((W - 1) / 2.0, (H - 1) / 2.0, ra1, dec1));
    NS_CHECK(r.pixelToSky((NW - 1) / 2.0, (NH - 1) / 2.0, ra2, dec2));
    NS_CHECK_NEAR(ra1, ra2, 1e-6);
    NS_CHECK_NEAR(dec1, dec2, 1e-6);
}

NS_TEST(wcs_crop_is_exact_translation) {
    // The sky at pixel (x, y) of the original must equal the sky at
    // (x - x0, y - y0) of the crop — bit-exact, no resampling involved.
    Wcs w = Wcs::fromHeader(tanHeader(148.9, 69.07, 1030.5, 694.5, 1.2));
    const int x0 = 350, y0 = 120;
    Wcs c = w.cropped(x0, y0);
    NS_CHECK(c.valid());
    for (double x : { 400.0, 700.0, 1200.5 })
        for (double y : { 150.0, 600.0, 900.25 }) {
            double ra1, dec1, ra2, dec2;
            NS_CHECK(w.pixelToSky(x, y, ra1, dec1));
            NS_CHECK(c.pixelToSky(x - x0, y - y0, ra2, dec2));
            NS_CHECK_NEAR(ra1, ra2, 1e-12);
            NS_CHECK_NEAR(dec1, dec2, 1e-12);
        }
    NS_CHECK_NEAR(c.pixelScaleArcsec(), w.pixelScaleArcsec(), 1e-12);
}

NS_TEST(wcs_emitted_cards_reparse_identically) {
    // appendFitsCards must round-trip through the keyword parser exactly —
    // this is how a crop of a property-only XISF keeps its plate solution.
    Wcs w = Wcs::fromHeader(tanHeader(210.5, 54.3, 400.5, 300.5, 1.2)).cropped(37, 91);
    ImageHeader h;
    w.appendFitsCards(h);
    Wcs r = Wcs::fromHeader(h);
    NS_CHECK(r.valid());
    double ra1, dec1, ra2, dec2;
    NS_CHECK(w.pixelToSky(123.25, 456.75, ra1, dec1));
    NS_CHECK(r.pixelToSky(123.25, 456.75, ra2, dec2));
    NS_CHECK_NEAR(ra1, ra2, 1e-10);
    NS_CHECK_NEAR(dec1, dec2, 1e-10);
}

NS_TEST(wcs_formatting) {
    NS_CHECK(Wcs::formatRa(0.0).startsWith("00:00:00"));
    NS_CHECK(Wcs::formatRa(187.5).startsWith("12:30:00"));
    const QString d = Wcs::formatDec(-45.25);
    NS_CHECK(d.contains("45") && d.contains("15"));
    NS_CHECK(d.startsWith(QChar(0x2212)) || d.startsWith('-'));  // − or -
}

NS_TEST(wcs_pointing_parse) {
    ImageHeader sexa;
    sexa.cards.push_back({ "OBJCTRA",  "'12 30 00'",  QString() });
    sexa.cards.push_back({ "OBJCTDEC", "'-45 15 00'", QString() });
    double ra = 0, dec = 0;
    NS_CHECK(Wcs::parsePointing(sexa, ra, dec));
    NS_CHECK_NEAR(ra, 187.5, 1e-6);
    NS_CHECK_NEAR(dec, -45.25, 1e-6);

    ImageHeader deg;
    deg.cards.push_back({ "RA",  "10.5",   QString() });
    deg.cards.push_back({ "DEC", "-20.25", QString() });
    NS_CHECK(Wcs::parsePointing(deg, ra, dec));
    NS_CHECK_NEAR(ra, 10.5, 1e-6);
    NS_CHECK_NEAR(dec, -20.25, 1e-6);
}

NS_TEST(wcs_parity_as_displayed) {
    // The app draws pixel y DOWN the screen. A standard solution (north up,
    // east left with y UP: CD1_1 < 0, CD2_2 > 0) is therefore shown mirrored;
    // one flip of either axis restores the sky's parity, a rotation never does.
    Wcs w = Wcs::fromHeader(tanHeader(180.0, 45.0, 64.5, 64.5, 2.0));
    NS_CHECK(w.mirroredOnScreen());
    NS_CHECK(!w.transformed(Wcs::PixelXform::FlipV, 128, 128).mirroredOnScreen());
    NS_CHECK(!w.transformed(Wcs::PixelXform::FlipH, 128, 128).mirroredOnScreen());
    NS_CHECK(w.transformed(Wcs::PixelXform::RotCW, 128, 128).mirroredOnScreen());
    NS_CHECK(w.rotated(37.0, 128, 128, 180, 180).mirroredOnScreen());
    // After the vertical flip north is up: dec increases toward smaller y.
    const Wcs f = w.transformed(Wcs::PixelXform::FlipV, 128, 128);
    double ra = 0, dec = 0, ra2 = 0, dec2 = 0;
    NS_CHECK(f.pixelToSky(64, 64, ra, dec) && f.pixelToSky(64, 44, ra2, dec2));
    NS_CHECK(dec2 > dec);
    // ... and east is to the left: RA increases toward smaller x.
    NS_CHECK(f.pixelToSky(44, 64, ra2, dec2));
    NS_CHECK(ra2 > ra);
    NS_CHECK(!Wcs().mirroredOnScreen());           // no solution: no claim
}

// A TAN solution rotated by rotDeg, standard parity (det < 0) or the other:
// CD = R(rot) . diag(p s, s), so det(CD) = p s^2.
static Wcs rotatedTan(double rotDeg, bool standardParity, int w, int h) {
    const double s = 2.0 / 3600.0, th = rotDeg * M_PI / 180.0;
    const double c = std::cos(th), sn = std::sin(th);
    const double p = standardParity ? -1.0 : 1.0;
    ImageHeader hd;
    hd.cards.push_back({ "CTYPE1", "'RA---TAN'", QString() });
    hd.cards.push_back({ "CTYPE2", "'DEC--TAN'", QString() });
    addNum(hd, "CRVAL1", 150.0); addNum(hd, "CRVAL2", 20.0);
    addNum(hd, "CRPIX1", (w + 1) / 2.0); addNum(hd, "CRPIX2", (h + 1) / 2.0);
    addNum(hd, "CD1_1", p * s * c);  addNum(hd, "CD1_2", -s * sn);
    addNum(hd, "CD2_1", p * s * sn); addNum(hd, "CD2_2", s * c);
    return Wcs::fromHeader(hd);
}

NS_TEST(wcs_sky_orient_plan) {
    // A standard FITS frame (north up with y UP): one vertical flip, exactly.
    {
        const Wcs w = Wcs::fromHeader(tanHeader(180.0, 45.0, 64.5, 48.5, 2.0));
        for (bool exact : { false, true }) {
            const Wcs::SkyOrientPlan p = w.skyOrientPlan(128, 96, exact);
            NS_CHECK(p.ops.size() == 1 && p.ops[0] == Wcs::PixelXform::FlipV);
            NS_CHECK(p.rotateDeg == 0.0);
        }
    }
    // Any rotation, both parities, a non-square frame: the lossless plan ends
    // unmirrored with north within 45 degrees of up, using at most one flip
    // and quarter turns; the exact plan's rotation is what remains.
    const int W = 200, H = 120;
    for (bool std_ : { true, false })
        for (double rot = -170.0; rot <= 180.0; rot += 23.0) {
            const Wcs w = rotatedTan(rot, std_, W, H);
            NS_CHECK(w.valid());
            NS_CHECK(w.mirroredOnScreen() == std_);
            const Wcs::SkyOrientPlan p = w.skyOrientPlan(W, H, true);
            Wcs cur = w;
            int cw = W, ch = H, flips = 0;
            for (Wcs::PixelXform op : p.ops) {
                cur = cur.transformed(op, cw, ch);
                if (op == Wcs::PixelXform::RotCW || op == Wcs::PixelXform::RotCCW) std::swap(cw, ch);
                else ++flips;
            }
            NS_CHECK(flips == (std_ ? 1 : 0));
            NS_CHECK(p.ops.size() <= 3);
            NS_CHECK(!cur.mirroredOnScreen());
            const double rel = cur.northUpDelta(cw, ch);
            NS_CHECK(std::fabs(rel) <= 45.0 + 1e-6);
            NS_CHECK_NEAR(p.rotateDeg, std::fabs(rel) >= 0.01 ? rel : 0.0, 1e-9);
            NS_CHECK(w.skyOrientPlan(W, H, false).rotateDeg == 0.0);
        }
    NS_CHECK(Wcs().skyOrientPlan(100, 100, true).empty());     // no solution: nothing
}

int main() { return nstest::runAll(); }
