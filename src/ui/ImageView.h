#pragma once
//
// ImageView — the central canvas. Shows the stretched image and provides the
// inspection interactions from the mockup:
//   * left-drag a rectangle  -> zoom to that region
//   * wheel                  -> zoom in / out at cursor
//   * right-drag or middle-drag -> pan (right-click without drag -> context menu)
//   * Shift + left-drag      -> pan
//   * hover                  -> emit the pixel value under the cursor
//
#include <QGraphicsView>
#include "core/ImageData.h"

class QGraphicsScene;
class QGraphicsPixmapItem;
class QRubberBand;

namespace astro {

class ImageView : public QGraphicsView {
    Q_OBJECT
public:
    explicit ImageView(QWidget* parent = nullptr);

    void setDisplayImage(const QImage& img);
    void clearDisplay();            // drop the pixmap + scene (empty cell)
    // Measurement crosshair (Values in All Views): a small marker at image
    // pixel (x,y), in scene coordinates so it follows zoom/pan; cosmetic pen
    // (1 px on screen at any zoom). Negative x hides it.
    void setMarker(int x, int y);
    void setSource(const ImageData* img) { m_src = img; }   // for pixel readout
    void zoomToFit();
    void zoomToWidth();             // fill the viewport WIDTH (portrait images fill the screen; scroll vertically)
    void zoomActualSize();          // 1:1 — one image pixel per screen pixel, centred on the current view
    void zoomBy(double factor);     // keyboard zoom about the viewport centre

    // The image-pixel rectangle currently visible in the viewport, clamped to
    // the image bounds (empty if nothing is shown). Used for region export.
    // NOTE: with a rotated navigation (a calibrated Match legitimately puts a
    // rotation into the viewport) this is the BOUNDING BOX of the visible
    // quad — a superset that includes off-screen pixels. Callers that must
    // never sample what the user cannot see (OT relevance masks, data crops)
    // use visibleInnerRect() instead.
    QRect visibleImageRect() const;

    // The largest axis-aligned image-pixel rectangle fully INSIDE the visible
    // region — a subset of what is shown, never off-screen sky. Equals
    // visibleImageRect() when the navigation is unrotated.
    QRect visibleInnerRect() const;

    // True when the navigation transform carries rotation (or shear), i.e.
    // the visible region is not an axis-aligned rectangle of image pixels.
    bool navigationRotated() const;

    // What the viewport shows, rendered from `display` (the full displayed
    // frame in image coordinates) at ~1 image pixel per output pixel through
    // the CURRENT navigation — rotation included. WYSIWYG region export.
    QImage renderVisible(const QImage& display) const;

    // Annotation drawing tools: while a tool is armed, left-drag draws the
    // shape (dashed preview) instead of the zoom rectangle; Text is a single
    // click. The tool disarms itself after each shape.
    enum class DrawTool { None, Ellipse, Line, Text, Register, SkyPatch, Box };
    void setDrawTool(DrawTool t);
    // DS9-style contrast/bias drag. Ctrl/Cmd + left-drag and Ctrl/Alt/Cmd +
    // right-drag always do it; with this on, the PLAIN right-drag does too,
    // as in DS9 (pan then stays on the middle button and Shift + left-drag;
    // a right-CLICK is still the menu).
    void setRightDragAdjusts(bool on) { m_rightAdjusts = on; }
    // Interactive preview: a freshly rendered patch of the VISIBLE region,
    // laid over the (stale) full-frame pixmap while a display drag runs.
    // `sceneRect` is the image-pixel rectangle it covers; the patch may be
    // decimated (fewer pixels than the rect). Any full frame replaces it.
    void setPreviewPatch(const QImage& img, const QRectF& sceneRect);
    void clearPreviewPatch();
    DrawTool drawTool() const { return m_tool; }

    bool hasImage() const { return m_item != nullptr; }
    QSizeF imageSize() const;             // scene-rect size (image pixels)
    // Copy another view's zoom + centre (linked navigation); re-emission guarded.
    void adoptNavigation(const ImageView* src);
    // Calibrated variant: worlds map each view's scene onto a shared reference
    // frame; the correspondence captured at link time is maintained under any
    // zoom/pan of `src`. Identity worlds reduce to adoptNavigation.
    void adoptNavigationCalibrated(const ImageView* src, const QTransform& srcWorld,
                                   const QTransform& dstWorld);

signals:
    void pixelHovered(int x, int y, double r, double g, double b, bool valid);
    void viewNavigated();                 // user zoomed/panned/fit this view
    // Neutral-black picker: a small rectangle dragged over empty sky
    // (scene coordinates, a rectangle of whole pixels once rounded out;
    // normalized rect).
    void skyPatchPicked(double x, double y, double w, double h);
    // Right-click without drag. x/y are image pixels; onImage says whether the
    // click landed inside the image bounds.
    void contextMenuRequested(const QPoint& globalPos, int x, int y, bool onImage);
    // Drawing-tool results, in PIXEL coordinates (the centre of pixel (i, j)
    // at (i, j): the mouse position in the scene less half a pixel, see
    // core/PixelCoords.h), ready to be stored in an annotation.
    void ellipseDrawn(double cx, double cy, double a, double b);
    void boxDrawn(double cx, double cy, double halfW, double halfH);   // dragged corner to corner
    void lineDrawn(double x1, double y1, double x2, double y2);
    void textPointPicked(double x, double y);
    // Register tool: a feature clicked. SCENE coordinates, like the view
    // transforms the pick is combined with.
    void registerPointPicked(double x, double y);
    void drawToolFinished();       // tool disarmed — uncheck the toolbar button
    void annotationsEdited();      // user finished dragging annotation items
    // Left-press resolved: on an annotation item (isHandle for resize squares)
    // or empty sky. MainWindow uses it to drive which annotation shows handles.
    void annotationPressed(const QPointF& scenePos, bool isHandle);
    void annotationDragged();      // live item drag in progress (each move tick)
    void annotationDoubleClicked(const QPointF& scenePos);   // open the edit dialog
    void listKeyDropped(const QString& key);  // image-list row dropped onto this view
    // Contrast/bias drag in progress: the pointer as fractions of the
    // viewport (0..1 from the left / from the top) — DS9 reads bias off x
    // and contrast off y, absolutely, so the position IS the setting.
    void contrastBiasDragged(double fx, double fy);
    // Brackets one contrast/bias gesture: true on the first real movement,
    // false on release.
    void contrastBiasDragging(bool active);

protected:
    void paintEvent(QPaintEvent*) override;
    void drawForeground(QPainter* p, const QRectF& rect) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dragMoveEvent(QDragMoveEvent*) override;
    void dropEvent(QDropEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;

private:
    QGraphicsScene* m_scene = nullptr;
    int m_markX = -1, m_markY = -1;   // measurement crosshair, image px
    QGraphicsPixmapItem* m_item = nullptr;
    QGraphicsPixmapItem* m_patch = nullptr;   // interactive preview overlay (z just above m_item)
    QRubberBand* m_band = nullptr;
    QPoint m_press;
    bool m_banding = false;
    bool m_panning = false;
    QPoint m_panLast;
    QPoint m_panStart;
    DrawTool m_tool = DrawTool::None;
    bool m_drawing = false;
    bool m_itemDrag = false;               // interacting with a selectable annotation
    bool m_handleDrag = false;             // that item is a resize handle
    QPointF m_drawStart;
    QGraphicsItem* m_preview = nullptr;    // dashed rubber shape while dragging
    const ImageData* m_src = nullptr;
    bool m_adopting = false;               // suppress viewNavigated during adoptNavigation
    bool m_rightAdjusts = false;           // right-drag = contrast/bias (DS9 mouse)
    bool m_cbDrag = false, m_cbMoved = false;
    Qt::MouseButton m_cbButton = Qt::NoButton;
    QPoint m_cbStart;
    void requestContextMenuAt(const QPoint& pos, const QPoint& globalPos);
};

} // namespace astro
