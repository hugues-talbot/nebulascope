#pragma once
//
// The two pixel coordinate systems of the application, and the one place
// where they are converted.
//
//   PIXEL coordinates   The centre of pixel (i, j) is at (i, j); the image
//                       covers [-0.5, W - 0.5] x [-0.5, H - 0.5]. Used by the
//                       plate solution (Wcs), the hover readout, the PSF
//                       centroids, DS9 pixel regions (after the 1-based
//                       shift) and the annotations, in memory and in the
//                       sidecar file. A flip maps x to (W - 1) - x.
//
//   SCENE coordinates   What Qt draws in: pixel (i, j) covers [i, i+1) x
//                       [j, j+1), so its centre is at (i + 0.5, j + 0.5) and
//                       the image covers [0, W] x [0, H]. Used for mouse
//                       positions (QGraphicsView::mapToScene), for rectangles
//                       of whole pixels (crop, sky patch, visible region) and
//                       for the items in the scene.
//
// The pixel that contains a scene point is floor(scene); the pixel nearest
// to a pixel-coordinate point is round(pixel).
//
#include <QPointF>

namespace astro {

constexpr double kPixelCentre = 0.5;

inline QPointF pixelToScene(const QPointF& p) {
    return { p.x() + kPixelCentre, p.y() + kPixelCentre };
}
inline QPointF sceneToPixel(const QPointF& p) {
    return { p.x() - kPixelCentre, p.y() - kPixelCentre };
}

} // namespace astro
