#pragma once
#include <vector>
//
// Wcs — a linear World Coordinate System solution (gnomonic / TAN projection),
// parsed from the shared ImageHeader. Covers the solutions written by
// PixInsight's ImageSolver, ASTAP, astrometry.net, etc., which store the
// standard FITS keywords (CRVALn, CRPIXn, CDn_m — with PC/CDELT and
// CDELT+CROTA2 fallbacks). XISF carries the same keywords embedded, so both
// container formats share this parser.
//
// PixInsight stores its solutions as XISF properties: AstrometricSolution:*
// from 1.9.6 on (XISF specification, Revision 1; no WCS keywords are written
// any more), PCL:AstrometricSolution:* before. Only the linear layer is read
// here (projection, reference point, 2x2 matrix): the best linear
// approximation to a solution that may also carry a distortion model.
//
#include "core/ImageHeader.h"
#include <QString>

namespace astro {

class Wcs {
public:
    static Wcs fromHeader(const ImageHeader& h);

    bool valid() const { return m_valid; }

    // 0-based pixel coordinates with the CENTRE of pixel (i, j) at (i, j), as
    // used by the hover readout and the PSF centroids (FITS CRPIX is 1-based
    // and this converts internally; PixInsight's image coordinates, which put
    // that centre at (i + 0.5, j + 0.5), are converted on reading). These are
    // not Qt scene coordinates, where pixel (i, j) covers [i, i+1) x [j, j+1).
    // Returns false when !valid().
    bool pixelToSky(double x, double y, double& raDeg, double& decDeg) const;
    // Inverse: RA/Dec (degrees) → 0-based pixel. Returns false when !valid()
    // or the point is on the far hemisphere. Used by the grid overlay.
    bool skyToPixel(double raDeg, double decDeg, double& x, double& y) const;

    // Rebase the solution onto a rotated/flipped image. w/h are the image
    // dimensions BEFORE the transform (0-based pixel-centre convention, same as
    // the annotation transform).
    enum class PixelXform { RotCW, RotCCW, FlipH, FlipV };
    Wcs transformed(PixelXform op, int w, int h) const;

    // Rebase onto an arbitrarily rotated image (positive = visually CCW, same
    // convention as the pixel transform). w/h are the pre-rotation dimensions,
    // newW/newH the expanded canvas.
    Wcs rotated(double angleDeg, int w, int h, int newW, int newH) const;

    // Rebase onto a crop whose top-left is at (x0, y0) in 0-based pixels: a
    // pure CRPIX translation — CRVAL and the CD matrix are untouched, so the
    // solution stays exact over the kept pixels.
    Wcs cropped(int x0, int y0) const;

    // Emit the linear TAN solution as standard FITS cards (CTYPE/CRVAL/
    // CRPIX/CD) — e.g. so a crop of a property-only XISF still saves with a
    // readable plate solution. No-op when !valid().
    void appendFitsCards(ImageHeader& h) const;

    double pixelScaleArcsec() const;   // mean scale, arcsec/pixel
    double rotationDeg() const;        // position angle of +Y axis, approx.
    // Parity as THIS app draws the frame (pixel x to the right, pixel y
    // DOWN the screen — row 1 at the top). On the sky, east lies counter-
    // clockwise from north; that holds on screen iff det(CD) > 0 in these
    // axes. A standard FITS solution (north up, east left with y UP) has
    // det(CD) < 0 and is therefore shown mirrored here.
    bool mirroredOnScreen() const;
    // Visual counter-clockwise rotation (degrees, in (-180, 180]) that would
    // bring celestial north to screen-up at the centre of a w x h frame; NaN
    // without a solution.
    double northUpDelta(int w, int h) const;
    // The operations that show a w x h frame as the sky — parity restored,
    // north up. `ops` are lossless (one flip at most, then quarter turns)
    // and leave north within 45 degrees of up; `rotateDeg` is the remaining
    // visual-CCW rotation to put it exactly up (0 when exact = false, or
    // when nothing remains). When the frame is mirrored the flip is the one
    // that leaves the smaller rotation: a standard FITS needs one vertical
    // flip and nothing else.
    struct SkyOrientPlan {
        std::vector<PixelXform> ops;
        double rotateDeg = 0.0;
        bool empty() const { return ops.empty() && rotateDeg == 0.0; }
    };
    SkyOrientPlan skyOrientPlan(int w, int h, bool exact) const;

    static QString formatRa(double raDeg);    // "HH:MM:SS.ss"
    static QString formatDec(double decDeg);  // "±DD°MM′SS.s″"

    // Parse telescope-pointing keywords (RA/DEC as degrees, or OBJCTRA/OBJCTDEC
    // as sexagesimal "HH MM SS.s" / "±DD MM SS"). These are NOT a plate
    // solution — just one coordinate for the frame — but worth displaying.
    static bool parsePointing(const ImageHeader& h, double& raDeg, double& decDeg);

    QString summary() const;           // "1.21″/px · rotation −12.3° · TAN"

private:
    static Wcs fromFitsKeywords(const ImageHeader& h);
    static Wcs fromPclProperties(const ImageHeader& h);

    bool   m_valid = false;
    double m_crval1 = 0, m_crval2 = 0;   // reference RA/Dec, degrees
    double m_crpix1 = 0, m_crpix2 = 0;   // reference pixel, 1-based
    double m_cd11 = 0, m_cd12 = 0, m_cd21 = 0, m_cd22 = 0;   // deg/pixel
};

} // namespace astro
