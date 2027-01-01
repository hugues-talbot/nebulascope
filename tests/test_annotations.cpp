// Annotation layer and drawing tools: annotations hold PIXEL coordinates
// (the centre of pixel (i, j) at (i, j)), the Qt scene draws that centre at
// (i + 0.5, j + 0.5). These tests fix the half pixel between the two, in
// both directions: where the layer draws an annotation, and what the view
// reports when the user draws one with the mouse (core/PixelCoords.h).
#include "nstest.h"
#include "ui/AnnotationLayer.h"
#include "ui/ImageView.h"
#include "core/PixelCoords.h"
#include "core/Wcs.h"
#include "core/ImageHeader.h"
#include <QApplication>
#include <QGraphicsScene>
#include <QGraphicsEllipseItem>
#include <QGraphicsLineItem>
#include <QGraphicsRectItem>
#include <QGraphicsPathItem>
#include <QGraphicsSimpleTextItem>
#include <QMouseEvent>
#include <QImage>
#include <QSettings>
#include <QTemporaryDir>
#include <cmath>

using namespace astro;

namespace {

Annotation ellipseAt(double x, double y, double a, double b) {
    Annotation an;
    an.type = Annotation::Type::Ellipse;
    an.x = x; an.y = y; an.a = a; an.b = b;
    return an;
}

template <class T> std::vector<T*> itemsOf(QGraphicsScene& scene) {
    std::vector<T*> out;
    for (QGraphicsItem* it : scene.items())
        if (auto* t = qgraphicsitem_cast<T*>(it)) out.push_back(t);
    return out;
}

// The resize handle of the active annotation with this role ("a", "b", "p1", "p2").
QGraphicsItem* handle(QGraphicsScene& scene, const char* role) {
    for (QGraphicsItem* it : scene.items())
        if (it->data(1).isValid() && it->data(2).toString() == QLatin1String(role)) return it;
    return nullptr;
}

void click(QWidget* w, QEvent::Type type, const QPoint& p, Qt::MouseButton button,
           Qt::MouseButtons buttons) {
    QMouseEvent ev(type, QPointF(p), QPointF(w->mapToGlobal(p)), button, buttons, Qt::NoModifier);
    QApplication::sendEvent(w, &ev);
}

// North up, 2 arcsec/px, the reference at the centre of pixel (100, 50).
Wcs northUpAt100_50() {
    ImageHeader h;
    auto num = [&h](const char* k, double v) {
        h.cards.push_back({ QString::fromLatin1(k), QString::number(v, 'g', 15), QString() });
    };
    h.cards.push_back({ "CTYPE1", "'RA---TAN'", QString() });
    h.cards.push_back({ "CTYPE2", "'DEC--TAN'", QString() });
    num("CRVAL1", 180.0); num("CRVAL2", 45.0);
    num("CRPIX1", 101.0); num("CRPIX2", 51.0);          // FITS is 1-based
    num("CD1_1", -2.0 / 3600); num("CD1_2", 0.0);
    num("CD2_1", 0.0);         num("CD2_2", 2.0 / 3600);
    return Wcs::fromHeader(h);
}

} // namespace

NS_TEST(annotations_are_drawn_at_pixel_centres) {
    QGraphicsScene scene;
    AnnotationLayer layer(&scene);
    std::vector<Annotation> anns;
    anns.push_back(ellipseAt(10.0, 20.0, 3.0, 2.0));
    Annotation line;  line.type = Annotation::Type::Line;
    line.x = 5.0; line.y = 6.0; line.x2 = 8.0; line.y2 = 9.25;
    anns.push_back(line);
    Annotation box;   box.type = Annotation::Type::Box;
    box.x = 40.0; box.y = 30.0; box.a = 4.0; box.b = 2.0; box.angleDeg = 30.0;
    anns.push_back(box);
    Annotation text;  text.type = Annotation::Type::Text;
    text.x = 12.5; text.y = 7.0; text.label = "M 42";
    anns.push_back(text);
    layer.rebuild(64, 48, Wcs(), anns);

    // The ellipse on pixel (10, 20) is centred on that pixel's centre, which
    // the scene puts at (10.5, 20.5); its size is unchanged.
    const auto ells = itemsOf<QGraphicsEllipseItem>(scene);
    NS_CHECK(ells.size() == 1);
    if (ells.size() == 1) {
        const QPointF c = ells[0]->mapToScene(ells[0]->rect().center());
        NS_CHECK_NEAR(c.x(), 10.5, 1e-9);
        NS_CHECK_NEAR(c.y(), 20.5, 1e-9);
        NS_CHECK_NEAR(ells[0]->rect().width(), 6.0, 1e-9);
        NS_CHECK_NEAR(ells[0]->rect().height(), 4.0, 1e-9);
    }
    const auto lines = itemsOf<QGraphicsLineItem>(scene);
    NS_CHECK(lines.size() == 1);
    if (lines.size() == 1) {
        const QPointF p1 = lines[0]->mapToScene(lines[0]->line().p1());
        const QPointF p2 = lines[0]->mapToScene(lines[0]->line().p2());
        NS_CHECK_NEAR(p1.x(), 5.5, 1e-9);  NS_CHECK_NEAR(p1.y(), 6.5, 1e-9);
        NS_CHECK_NEAR(p2.x(), 8.5, 1e-9);  NS_CHECK_NEAR(p2.y(), 9.75, 1e-9);
    }
    // The box (no handles are shown yet, so it is the only rectangle).
    const auto rects = itemsOf<QGraphicsRectItem>(scene);
    NS_CHECK(rects.size() == 1);
    if (rects.size() == 1) {
        const QPointF c = rects[0]->mapToScene(rects[0]->rect().center());
        NS_CHECK_NEAR(c.x(), 40.5, 1e-9);
        NS_CHECK_NEAR(c.y(), 30.5, 1e-9);
    }
    const auto texts = itemsOf<QGraphicsSimpleTextItem>(scene);
    NS_CHECK(texts.size() == 1);
    if (texts.size() == 1) {
        NS_CHECK_NEAR(texts[0]->scenePos().x(), 13.0, 1e-9);
        NS_CHECK_NEAR(texts[0]->scenePos().y(), 7.5, 1e-9);
    }
}

NS_TEST(annotation_handles_and_drags_keep_pixel_coordinates) {
    QGraphicsScene scene;
    AnnotationLayer layer(&scene);
    std::vector<Annotation> anns;
    anns.push_back(ellipseAt(10.0, 20.0, 3.0, 2.0));
    Annotation line;  line.type = Annotation::Type::Line;
    line.x = 5.0; line.y = 6.0; line.x2 = 8.0; line.y2 = 9.0;
    anns.push_back(line);
    layer.rebuild(64, 48, Wcs(), anns);

    // Nothing was touched: nothing to commit, the model is unchanged.
    layer.setActive(0);
    NS_CHECK(!layer.commitMoves(anns));
    NS_CHECK_NEAR(anns[0].x, 10.0, 0.0);
    NS_CHECK_NEAR(anns[0].y, 20.0, 0.0);

    // The handle of the first semi-axis sits at the end of that axis, in the
    // scene: (10 + 3, 20) and half a pixel.
    QGraphicsItem* ha = handle(scene, "a");
    NS_CHECK(ha != nullptr);
    if (ha) {
        NS_CHECK_NEAR(ha->scenePos().x(), 13.5, 1e-9);
        NS_CHECK_NEAR(ha->scenePos().y(), 20.5, 1e-9);
        // Pulled 2 px outwards: the semi-axis grows by 2, the centre stays.
        ha->setPos(ha->pos() + QPointF(2.0, 0.0));
        NS_CHECK(layer.commitMoves(anns));
        NS_CHECK_NEAR(anns[0].a, 5.0, 1e-9);
        NS_CHECK_NEAR(anns[0].angleDeg, 0.0, 1e-9);
        NS_CHECK_NEAR(anns[0].x, 10.0, 1e-9);
        NS_CHECK_NEAR(anns[0].y, 20.0, 1e-9);
    }

    // A line's end handle dropped on the centre of pixel (30, 40), which is
    // (30.5, 40.5) in the scene, puts that end at (30, 40).
    layer.rebuild(64, 48, Wcs(), anns);
    layer.setActive(1);
    QGraphicsItem* hp = handle(scene, "p2");
    NS_CHECK(hp != nullptr);
    if (hp) {
        NS_CHECK_NEAR(hp->scenePos().x(), 8.5, 1e-9);
        NS_CHECK_NEAR(hp->scenePos().y(), 9.5, 1e-9);
        hp->setPos(QPointF(30.5, 40.5));
        NS_CHECK(layer.commitMoves(anns));
        NS_CHECK_NEAR(anns[1].x2, 30.0, 1e-9);
        NS_CHECK_NEAR(anns[1].y2, 40.0, 1e-9);
        NS_CHECK_NEAR(anns[1].x, 5.0, 1e-9);            // the other end did not move
        NS_CHECK_NEAR(anns[1].y, 6.0, 1e-9);
    }

    // Dragging a whole annotation is a pure offset.
    layer.rebuild(64, 48, Wcs(), anns);
    for (QGraphicsItem* it : scene.items())
        if (it->data(0).isValid() && it->data(0).toInt() == 0) it->setPos(2.0, 3.0);
    NS_CHECK(layer.commitMoves(anns));
    NS_CHECK_NEAR(anns[0].x, 12.0, 1e-9);
    NS_CHECK_NEAR(anns[0].y, 23.0, 1e-9);
}

NS_TEST(sky_positions_are_drawn_on_the_pixel_they_name) {
    // The plate solution says a star is at the centre of pixel (100, 50):
    // the circle of the Gaia overlay must be centred on that pixel's centre
    // on screen, and the meridian through it must cross that centre.
    const Wcs wcs = northUpAt100_50();
    NS_CHECK(wcs.valid());
    double x = 0, y = 0;
    NS_CHECK(wcs.skyToPixel(180.0, 45.0, x, y));
    NS_CHECK_NEAR(x, 100.0, 1e-6);
    NS_CHECK_NEAR(y, 50.0, 1e-6);

    QGraphicsScene scene;
    AnnotationLayer layer(&scene);
    layer.setGridVisible(true);
    layer.rebuild(200, 100, wcs, { ellipseAt(x, y, 6.0, 6.0) });

    const auto ells = itemsOf<QGraphicsEllipseItem>(scene);
    NS_CHECK(ells.size() == 1);
    if (ells.size() == 1) {
        const QPointF c = ells[0]->mapToScene(ells[0]->rect().center());
        NS_CHECK_NEAR(c.x(), 100.5, 1e-6);
        NS_CHECK_NEAR(c.y(), 50.5, 1e-6);
    }
    // The meridian RA = 180 degrees goes through the reference point, so it
    // is a straight vertical line in this projection: x = 100 in pixel
    // coordinates, 100.5 in the scene.
    bool meridian = false;
    for (QGraphicsPathItem* pi : itemsOf<QGraphicsPathItem>(scene)) {
        const QPainterPath path = pi->mapToScene(pi->path());
        if (path.elementCount() < 2) continue;
        bool vertical = true;
        for (int i = 0; i < path.elementCount(); ++i)
            if (std::fabs(path.elementAt(i).x - 100.5) > 1e-6) vertical = false;
        meridian = meridian || vertical;
    }
    NS_CHECK(meridian);
}

NS_TEST(drawing_tools_report_pixel_coordinates) {
    // A 64 x 48 image shown at 8 screen pixels per image pixel.
    ImageView view;
    view.resize(640, 480);
    view.setDisplayImage(QImage(64, 48, QImage::Format_RGB32));
    view.resetTransform();
    view.scale(8.0, 8.0);
    view.show();
    QApplication::processEvents();
    QWidget* vp = view.viewport();

    // A screen position in the middle of pixel (20, 10).
    const QPoint onPixel = view.mapFromScene(QPointF(20.5, 10.5));
    const QPointF inScene = view.mapToScene(onPixel);
    NS_CHECK(int(std::floor(inScene.x())) == 20 && int(std::floor(inScene.y())) == 10);

    // Text tool: one click. The annotation gets the pixel coordinates of the
    // click, (20, 10) for the middle of that pixel (to within the screen's
    // resolution, an eighth of a pixel here).
    double tx = -1, ty = -1; int nText = 0;
    QObject::connect(&view, &ImageView::textPointPicked,
                     [&](double px, double py) { tx = px; ty = py; ++nText; });
    view.setDrawTool(ImageView::DrawTool::Text);
    click(vp, QEvent::MouseButtonPress, onPixel, Qt::LeftButton, Qt::LeftButton);
    NS_CHECK(nText == 1);
    NS_CHECK_NEAR(tx, inScene.x() - 0.5, 1e-9);
    NS_CHECK_NEAR(ty, inScene.y() - 0.5, 1e-9);
    NS_CHECK_NEAR(tx, 20.0, 0.13);
    NS_CHECK_NEAR(ty, 10.0, 0.13);

    // Ellipse tool: press at the centre, release 6 px right and 4 px down.
    const QPoint away = view.mapFromScene(QPointF(26.5, 14.5));
    double cx = -1, cy = -1, ea = -1, eb = -1; int nEll = 0;
    QObject::connect(&view, &ImageView::ellipseDrawn,
                     [&](double x, double y, double a, double b) { cx = x; cy = y; ea = a; eb = b; ++nEll; });
    view.setDrawTool(ImageView::DrawTool::Ellipse);
    click(vp, QEvent::MouseButtonPress, onPixel, Qt::LeftButton, Qt::LeftButton);
    click(vp, QEvent::MouseMove, away, Qt::NoButton, Qt::LeftButton);
    click(vp, QEvent::MouseButtonRelease, away, Qt::LeftButton, Qt::NoButton);
    NS_CHECK(nEll == 1);
    NS_CHECK_NEAR(cx, inScene.x() - 0.5, 1e-9);
    NS_CHECK_NEAR(cy, inScene.y() - 0.5, 1e-9);
    NS_CHECK_NEAR(ea, 6.0, 0.13);                      // sizes are not shifted
    NS_CHECK_NEAR(eb, 4.0, 0.13);

    // Line tool: both ends.
    double lx1 = -1, ly1 = -1, lx2 = -1, ly2 = -1; int nLine = 0;
    QObject::connect(&view, &ImageView::lineDrawn, [&](double a, double b, double c, double d) {
        lx1 = a; ly1 = b; lx2 = c; ly2 = d; ++nLine; });
    view.setDrawTool(ImageView::DrawTool::Line);
    click(vp, QEvent::MouseButtonPress, onPixel, Qt::LeftButton, Qt::LeftButton);
    click(vp, QEvent::MouseMove, away, Qt::NoButton, Qt::LeftButton);
    click(vp, QEvent::MouseButtonRelease, away, Qt::LeftButton, Qt::NoButton);
    NS_CHECK(nLine == 1);
    NS_CHECK_NEAR(lx1, 20.0, 0.13);  NS_CHECK_NEAR(ly1, 10.0, 0.13);
    NS_CHECK_NEAR(lx2, 26.0, 0.13);  NS_CHECK_NEAR(ly2, 14.0, 0.13);

    // Box tool, dragged corner to corner: the centre is shifted, the half
    // sizes are not.
    double bx = -1, by = -1, bw = -1, bh = -1; int nBox = 0;
    QObject::connect(&view, &ImageView::boxDrawn, [&](double a, double b, double c, double d) {
        bx = a; by = b; bw = c; bh = d; ++nBox; });
    view.setDrawTool(ImageView::DrawTool::Box);
    click(vp, QEvent::MouseButtonPress, onPixel, Qt::LeftButton, Qt::LeftButton);
    click(vp, QEvent::MouseMove, away, Qt::NoButton, Qt::LeftButton);
    click(vp, QEvent::MouseButtonRelease, away, Qt::LeftButton, Qt::NoButton);
    NS_CHECK(nBox == 1);
    NS_CHECK_NEAR(bx, 23.0, 0.13);  NS_CHECK_NEAR(by, 12.0, 0.13);
    NS_CHECK_NEAR(bw, 3.0, 0.13);   NS_CHECK_NEAR(bh, 2.0, 0.13);

    // The round trip: the ellipse just drawn, given to the layer of the same
    // scene, is centred exactly where the mouse was pressed.
    AnnotationLayer layer(view.scene());
    layer.rebuild(64, 48, Wcs(), { ellipseAt(cx, cy, ea, eb) });
    const auto ells = itemsOf<QGraphicsEllipseItem>(*view.scene());
    NS_CHECK(ells.size() == 1);
    if (ells.size() == 1) {
        const QPointF c = ells[0]->mapToScene(ells[0]->rect().center());
        NS_CHECK_NEAR(c.x(), inScene.x(), 1e-9);
        NS_CHECK_NEAR(c.y(), inScene.y(), 1e-9);
    }
}

NS_TEST(pixel_and_scene_coordinates_convert_both_ways) {
    const QPointF p(12.25, 7.0);
    NS_CHECK_NEAR(pixelToScene(p).x(), 12.75, 0.0);
    NS_CHECK_NEAR(pixelToScene(p).y(), 7.5, 0.0);
    NS_CHECK_NEAR(sceneToPixel(pixelToScene(p)).x(), p.x(), 0.0);
    NS_CHECK_NEAR(sceneToPixel(pixelToScene(p)).y(), p.y(), 0.0);
    // The pixel that contains a scene point is the pixel nearest to the same
    // point in pixel coordinates.
    for (double s : { 0.0, 0.49, 0.5, 0.99, 20.0, 20.5, 20.999 })
        NS_CHECK(int(std::floor(s)) == int(std::lround(sceneToPixel({ s, s }).x() + 1e-12)));
}

int main(int argc, char** argv) {
    // A private settings directory, as for a scripted run of the application
    // (main.cpp): the preferences read by the layer are the built-in
    // defaults, never the user's, and nothing is written to theirs.
    QTemporaryDir settings;
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QApplication app(argc, argv);
    return nstest::runAll();
}
