// =====================================================================
//  tests/canvas/scale_wheel_smoke.cpp — scaling by the scroll wheel
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  Aaron's three steps are the specification:
//
//    1. Select the geometry you want to scale.
//    2. Select the scale tool from the toolbar.
//    3. Scroll wheel stops zoom and adjusts scale.
//
//  Step 3 is the one worth testing hardest, because the wheel means ZOOM
//  everywhere else in the program. The rule is that the tool takes it only
//  while active, and the tests below check BOTH halves of that: the wheel
//  scales with the tool active, and still zooms without it. Checking only
//  the first half would let a change that stole the wheel globally pass.
#include <QApplication>
#include <QStandardPaths>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>

#include "sketchcanvas.h"
#include "tools/scaletoolhandler.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace hobbycad;

static int fails = 0;
static void ck(bool ok, const char* what)
{
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++fails;
}
static bool near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) < eps; }

/// One wheel notch over the canvas.
static void notch(SketchCanvas& canvas, int direction, Qt::KeyboardModifiers mods)
{
    const QPointF at(canvas.width() / 2.0, canvas.height() / 2.0);
    QWheelEvent event(at, canvas.mapToGlobal(at.toPoint()), QPoint(0, 0),
                      QPoint(0, direction * 120), Qt::NoButton, mods,
                      Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&canvas, &event);
}

/// One HORIZONTAL wheel notch. On some platforms Alt turns a vertical wheel
/// into a horizontal one, so the tool has to read both.
static void notchSideways(SketchCanvas& canvas, int direction, Qt::KeyboardModifiers mods)
{
    const QPointF at(canvas.width() / 2.0, canvas.height() / 2.0);
    QWheelEvent event(at, canvas.mapToGlobal(at.toPoint()), QPoint(0, 0),
                      QPoint(direction * 120, 0), Qt::NoButton, mods,
                      Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&canvas, &event);
}

/// Click to apply the gesture.
static void apply(SketchCanvas& canvas)
{
    const QPointF at(canvas.width() / 2.0, canvas.height() / 2.0);
    QMouseEvent press(QEvent::MouseButtonPress, at, canvas.mapToGlobal(at.toPoint()),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&canvas, &press);
}

/// The first rectangle's width and height, from its corner points.
static void boxSize(const SketchCanvas& canvas, double& w, double& h)
{
    w = h = 0.0;
    for (const SketchEntity& e : canvas.entities()) {
        if (e.type != sketch::EntityType::Rectangle || e.points.size() < 2) continue;
        double minX = e.points[0].x, maxX = e.points[0].x;
        double minY = e.points[0].y, maxY = e.points[0].y;
        for (const Point3& p : e.points) {
            minX = std::min(minX, p.x); maxX = std::max(maxX, p.x);
            minY = std::min(minY, p.y); maxY = std::max(maxY, p.y);
        }
        w = maxX - minX;
        h = maxY - minY;
        return;
    }
}

/// The width of the line entity, which is what a scale should change.
static double lineWidth(const SketchCanvas& canvas)
{
    for (const SketchEntity& e : canvas.entities()) {
        if (e.type != sketch::EntityType::Line || e.points.size() < 2) continue;
        return std::fabs(e.points[1].x - e.points[0].x);
    }
    return 0.0;
}

int main(int argc, char** argv)
{
    QStandardPaths::setTestModeEnabled(true);
    QApplication app(argc, argv);
    std::printf("scale by the wheel\n");

    // ---- the step is multiplicative ---------------------------------
    // Additive steps do not come back: the factor can be driven to zero or
    // negative, and up-then-down is not symmetric. Multiplicative does.
    {
        const double coarse = ScaleToolHandler::stepFactor(false);
        const double fine = ScaleToolHandler::stepFactor(true);
        ck(coarse > 1.0 && fine > 1.0, "both steps grow");
        ck(fine < coarse, "Shift is the finer step");
        double f = 1.0;
        for (int i = 0; i < 7; ++i) f *= coarse;
        for (int i = 0; i < 7; ++i) f /= coarse;
        ck(near(f, 1.0, 1e-12), "seven notches up then seven down returns EXACTLY to 1");
    }

    SketchCanvas canvas;
    canvas.resize(400, 300);

    // A 10-wide line, selected.
    SketchEntity line(sketch::createLine(1, QPointF(0, 0), QPointF(10, 0)));
    canvas.setSketchContents({line}, {}, {});

    // ---- without the tool, the wheel still zooms --------------------
    // The half of the rule that a careless change would break.
    {
        canvas.setActiveTool(SketchTool::Select);
        const double zoomBefore = canvas.zoomFactor();
        const double widthBefore = lineWidth(canvas);
        notch(canvas, +1, Qt::NoModifier);
        ck(canvas.zoomFactor() > zoomBefore, "with no tool active the wheel ZOOMS");
        ck(near(lineWidth(canvas), widthBefore),
           "and the geometry is untouched, because zoom is a view change");
    }

    // ---- with the tool, the wheel scales ---------------------------
    {
        canvas.selectEntity(1, false);
        canvas.setActiveTool(SketchTool::Scale);
        const double zoomBefore = canvas.zoomFactor();
        const double widthBefore = lineWidth(canvas);

        notch(canvas, +1, Qt::NoModifier);
        ck(near(canvas.zoomFactor(), zoomBefore),
           "with the Scale tool active the wheel does NOT zoom");
        // Nothing is committed during the gesture, so the geometry has not
        // moved yet: that is what makes the whole roll one undo.
        ck(near(lineWidth(canvas), widthBefore),
           "and nothing is committed yet: the roll is a preview");

        // Applying commits it, once.
        const QPointF at(canvas.width() / 2.0, canvas.height() / 2.0);
        QMouseEvent press(QEvent::MouseButtonPress, at, canvas.mapToGlobal(at.toPoint()),
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&canvas, &press);

        const double after = lineWidth(canvas);
        ck(after > widthBefore, "clicking applies the scale");
        ck(near(after, widthBefore * ScaleToolHandler::stepFactor(false), 1e-6),
           "by exactly one notch, no more and no less");

        // And it is ONE undo for the whole gesture.
        canvas.undo();
        ck(near(lineWidth(canvas), widthBefore), "one undo puts it back");
    }

    // ---- Escape abandons ------------------------------------------
    {
        canvas.selectEntity(1, false);
        canvas.setActiveTool(SketchTool::Scale);
        const double widthBefore = lineWidth(canvas);
        notch(canvas, +1, Qt::NoModifier);
        notch(canvas, +1, Qt::NoModifier);
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(&canvas, &esc);
        ck(near(lineWidth(canvas), widthBefore),
           "Escape abandons the gesture, and nothing was committed to undo");

        // After Escape the wheel is no longer the tool's, so it zooms again.
        const double zoomBefore = canvas.zoomFactor();
        notch(canvas, +1, Qt::NoModifier);
        ck(canvas.zoomFactor() > zoomBefore, "and the wheel goes back to zooming");
    }


    // ---- the modifiers: one key per axis, Shift for fine -------------
    // Aaron, 2026-09-18: "non-uniform X and Y scale can probably be done with
    // some combination of Ctrl, Shift, Alt."
    std::printf("scale by the wheel: the modifiers\n");
    {
        // The mapping itself, checked as a table so a change to it is loud.
        // The shared scheme in wheelmodifiers.h, which a pattern's spacing
        // uses as well.
        const WheelAxes none = wheelAxesFor(Qt::NoModifier);
        const WheelAxes ctrl = wheelAxesFor(Qt::ControlModifier);
        const WheelAxes alt = wheelAxesFor(Qt::AltModifier);
        const WheelAxes both = wheelAxesFor(Qt::ControlModifier | Qt::AltModifier);
        const WheelAxes shift = wheelAxesFor(Qt::ShiftModifier);
        ck(wheelFine(Qt::ShiftModifier) && !wheelFine(Qt::ControlModifier),
           "Shift, and only Shift, asks for the fine step");
        ck(none.x && none.y, "no modifier scales both axes: the uniform scale");
        ck(ctrl.x && !ctrl.y, "Ctrl scales the WIDTH only");
        ck(!alt.x && alt.y, "Alt scales the HEIGHT only");
        ck(both.x && both.y,
           "Ctrl and Alt together mean both, so no combination is a dead key");
        ck(shift.x && shift.y, "Shift picks no axis: it only makes the step fine");
    }

    {
        // Ctrl stretches the width and leaves the height alone.
        SketchCanvas sc;
        sc.resize(400, 300);
        SketchEntity box(sketch::createRectangle(1, QPointF(-5, -2), QPointF(5, 2)));
        sc.setSketchContents({box}, {}, {});
        sc.selectEntity(1, false);
        sc.setActiveTool(SketchTool::Scale);

        double w0 = 0, h0 = 0;
        boxSize(sc, w0, h0);
        notch(sc, +1, Qt::ControlModifier);
        apply(sc);
        double w1 = 0, h1 = 0;
        boxSize(sc, w1, h1);
        ck(near(w1, w0 * ScaleToolHandler::stepFactor(false), 1e-6),
           "Ctrl+wheel stretches the width by one notch");
        ck(near(h1, h0, 1e-6), "and leaves the height EXACTLY as it was");
    }

    {
        // Alt stretches the height, and must work when the platform turns
        // Alt+wheel into a horizontal scroll, or Alt would silently do nothing.
        SketchCanvas sc;
        sc.resize(400, 300);
        SketchEntity box(sketch::createRectangle(1, QPointF(-5, -2), QPointF(5, 2)));
        sc.setSketchContents({box}, {}, {});
        sc.selectEntity(1, false);
        sc.setActiveTool(SketchTool::Scale);

        double w0 = 0, h0 = 0;
        boxSize(sc, w0, h0);
        notchSideways(sc, +1, Qt::AltModifier);
        apply(sc);
        double w1 = 0, h1 = 0;
        boxSize(sc, w1, h1);
        ck(near(h1, h0 * ScaleToolHandler::stepFactor(false), 1e-6),
           "Alt+wheel stretches the height, even when it arrives as a SIDEWAYS scroll");
        ck(near(w1, w0, 1e-6), "and leaves the width alone");
    }

    {
        // Ctrl+Shift is the fine width step.
        SketchCanvas sc;
        sc.resize(400, 300);
        SketchEntity box(sketch::createRectangle(1, QPointF(-5, -2), QPointF(5, 2)));
        sc.setSketchContents({box}, {}, {});
        sc.selectEntity(1, false);
        sc.setActiveTool(SketchTool::Scale);

        double w0 = 0, h0 = 0;
        boxSize(sc, w0, h0);
        notch(sc, +1, Qt::ControlModifier | Qt::ShiftModifier);
        apply(sc);
        double w1 = 0, h1 = 0;
        boxSize(sc, w1, h1);
        ck(near(w1, w0 * ScaleToolHandler::stepFactor(true), 1e-6),
           "Ctrl+Shift+wheel is the FINE width step");
        ck(near(h1, h0, 1e-6), "still leaving the height alone");
    }

    // ---- a stretch turns a circle into an ellipse, and says so -------
    {
        SketchCanvas sc;
        sc.resize(400, 300);
        SketchEntity circle(sketch::createCircle(1, QPointF(0, 0), 5.0));
        sc.setSketchContents({circle}, {}, {});
        sc.selectEntity(1, false);
        sc.setActiveTool(SketchTool::Scale);

        QString said;
        QObject::connect(&sc, &SketchCanvas::toolHintChanged,
                         [&](const QString& h) { said = h; });
        notch(sc, +1, Qt::ControlModifier);
        apply(sc);

        bool isEllipse = false;
        for (const SketchEntity& e : sc.entities())
            if (e.id == 1 && e.type == sketch::EntityType::Ellipse) isEllipse = true;
        ck(isEllipse, "a circle stretched with Ctrl becomes an ellipse");
        ck(said.contains(QStringLiteral("ellipse"), Qt::CaseInsensitive),
           "and the person is TOLD, because a change of type is not silent");
    }


    // ---- a pattern's spacing on the wheel ---------------------------
    // Same scheme as scale, on the Pattern tool with a pattern selected.
    // Every notch is visible, the finished gesture is ONE undo step, and
    // Escape puts it back.
    std::printf("scale by the wheel: pattern spacing\n");
    {
        SketchCanvas sc;
        sc.resize(400, 300);
        SketchEntity src(sketch::createLine(1, QPointF(0, 0), QPointF(4, 0)));
        sc.setSketchContents({src}, {}, {});
        sc.selectEntity(1, false);
        sketch::RectPatternDef def;
        def.countX = 3;
        def.countY = 2;
        def.distanceX = 20.0;
        def.distanceY = 10.0;
        ck(sc.createRectPattern(def), "a 3 by 2 pattern is made");

        int gid = -1;
        for (const SketchGroup& g : sc.groups()) if (g.hasPattern) gid = g.id;
        const auto spacing = [&](double& x, double& y) {
            for (const SketchGroup& g : sc.groups())
                if (g.id == gid) { x = g.pattern.distanceX; y = g.pattern.distanceY; }
        };
        sc.selectGroup(gid);
        sc.setActiveTool(SketchTool::Pattern);

        const double zoomBefore = sc.zoomFactor();
        notch(sc, +1, Qt::ControlModifier);
        ck(near(sc.zoomFactor(), zoomBefore), "with a pattern selected the wheel does NOT zoom");

        double x = 0, y = 0;
        spacing(x, y);
        ck(near(x, 21.0) && near(y, 10.0),
           "Ctrl+wheel moves the ACROSS spacing by 5 percent and leaves DOWN alone");

        notch(sc, +1, Qt::AltModifier);
        spacing(x, y);
        ck(near(x, 21.0) && near(y, 10.5), "Alt+wheel moves DOWN only");

        apply(sc);
        spacing(x, y);
        ck(near(x, 21.0) && near(y, 10.5), "a click applies what was shown");

        // Two notches, one undo.
        sc.undo();
        spacing(x, y);
        ck(near(x, 20.0) && near(y, 10.0),
           "ONE undo takes back the whole gesture, not one notch of it");
    }

    {
        // Escape abandons, and the instances go back with the numbers.
        SketchCanvas sc;
        sc.resize(400, 300);
        SketchEntity src(sketch::createLine(1, QPointF(0, 0), QPointF(4, 0)));
        sc.setSketchContents({src}, {}, {});
        sc.selectEntity(1, false);
        sketch::RectPatternDef def;
        def.countX = 3;
        def.distanceX = 20.0;
        sc.createRectPattern(def);
        int gid = -1;
        for (const SketchGroup& g : sc.groups()) if (g.hasPattern) gid = g.id;
        sc.selectGroup(gid);
        sc.setActiveTool(SketchTool::Pattern);

        const auto farthestX = [&]() {
            double far = 0.0;
            for (const SketchEntity& e : sc.entities())
                if (e.patternSourceId == 1)
                    for (const Point3& p : e.points) far = std::max(far, p.x);
            return far;
        };
        const double before = farthestX();
        notch(sc, +1, Qt::NoModifier);
        notch(sc, +1, Qt::NoModifier);
        ck(farthestX() > before, "while rolling, the instances really move: the preview is live");

        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(&sc, &esc);
        ck(near(farthestX(), before, 1e-9), "Escape puts every instance back");
        double x = 0;
        for (const SketchGroup& g : sc.groups()) if (g.id == gid) x = g.pattern.distanceX;
        ck(near(x, 20.0), "and the definition with them");
    }

    {
        // Linked spacings: either key moves both, once.
        SketchCanvas sc;
        sc.resize(400, 300);
        SketchEntity src(sketch::createLine(1, QPointF(0, 0), QPointF(4, 0)));
        sc.setSketchContents({src}, {}, {});
        sc.selectEntity(1, false);
        sketch::RectPatternDef def;
        def.countX = 2;
        def.countY = 2;
        def.distanceX = 20.0;
        def.distanceY = 10.0;
        def.linkSpacing = true;
        def.spacingRatio = 0.5;
        sc.createRectPattern(def);
        int gid = -1;
        for (const SketchGroup& g : sc.groups()) if (g.hasPattern) gid = g.id;
        sc.selectGroup(gid);
        sc.setActiveTool(SketchTool::Pattern);

        notch(sc, +1, Qt::AltModifier);
        double x = 0, y = 0;
        for (const SketchGroup& g : sc.groups())
            if (g.id == gid) { x = g.pattern.distanceX; y = g.pattern.distanceY; }
        ck(near(y, 10.5) && near(x, 21.0),
           "linked, Alt moves the whole grid and keeps the ratio");
    }

    {
        // A circular pattern has a count and a sweep, not a spacing, so the
        // wheel is handed back to zoom rather than doing something surprising.
        SketchCanvas sc;
        sc.resize(400, 300);
        SketchEntity src(sketch::createLine(1, QPointF(0, 0), QPointF(4, 0)));
        sc.setSketchContents({src}, {}, {});
        sc.selectEntity(1, false);
        sketch::CircPatternDef def;
        sc.createCircPattern(def, false);
        int gid = -1;
        for (const SketchGroup& g : sc.groups()) if (g.hasPattern) gid = g.id;
        sc.selectGroup(gid);
        sc.setActiveTool(SketchTool::Pattern);

        const double zoomBefore = sc.zoomFactor();
        notch(sc, +1, Qt::NoModifier);
        ck(sc.zoomFactor() > zoomBefore,
           "with a CIRCULAR pattern selected the wheel still zooms: it has no spacing");
    }

    {
        // A path pattern has one spacing, stepped the same way.
        SketchCanvas sc;
        sc.resize(400, 300);
        SketchEntity src(sketch::createLine(1, QPointF(0, -10), QPointF(4, -10)));
        SketchEntity guide(sketch::createLine(2, QPointF(0, 0), QPointF(200, 0)));
        guide.isConstruction = true;
        sc.setSketchContents({src, guide}, {}, {});
        sc.selectEntity(1, false);
        ck(sc.createPathPattern(2, Point2D(0, 0)), "a path pattern is made");
        int gid = -1;
        for (const SketchGroup& g : sc.groups()) if (g.hasPattern) gid = g.id;
        double before = 0;
        for (const SketchGroup& g : sc.groups()) if (g.id == gid) before = g.pathPattern.spacing;
        sc.selectGroup(gid);
        sc.setActiveTool(SketchTool::Pattern);

        notch(sc, +1, Qt::ShiftModifier);
        apply(sc);
        double after = 0;
        for (const SketchGroup& g : sc.groups()) if (g.id == gid) after = g.pathPattern.spacing;
        ck(near(after, before + std::max(std::fabs(before), 1.0) * 0.01, 1e-9),
           "Shift+wheel steps a path pattern's spacing by the fine 1 percent");
    }


    // ---- Enter applies, for both gestures ---------------------------
    // Enter was documented from the start and never worked: the canvas only
    // asked a tool about keys while it was drawing, and a wheel gesture is
    // not drawing. The tests above all applied by clicking, so nothing
    // noticed. These press Enter.
    std::printf("scale by the wheel: Enter applies\n");
    {
        SketchCanvas sc;
        sc.resize(400, 300);
        SketchEntity line(sketch::createLine(1, QPointF(0, 0), QPointF(10, 0)));
        sc.setSketchContents({line}, {}, {});
        sc.selectEntity(1, false);
        sc.setActiveTool(SketchTool::Scale);
        notch(sc, +1, Qt::NoModifier);
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(&sc, &enter);
        ck(near(lineWidth(sc), 10.0 * ScaleToolHandler::stepFactor(false), 1e-6),
           "Enter applies a scale, not only a click");
    }
    {
        SketchCanvas sc;
        sc.resize(400, 300);
        SketchEntity src(sketch::createLine(1, QPointF(0, 0), QPointF(4, 0)));
        sc.setSketchContents({src}, {}, {});
        sc.selectEntity(1, false);
        sketch::RectPatternDef def;
        def.countX = 3;
        def.distanceX = 20.0;
        sc.createRectPattern(def);
        int gid = -1;
        for (const SketchGroup& g : sc.groups()) if (g.hasPattern) gid = g.id;
        sc.selectGroup(gid);
        sc.setActiveTool(SketchTool::Pattern);
        notch(sc, +1, Qt::NoModifier);
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(&sc, &enter);
        double x = 0;
        for (const SketchGroup& g : sc.groups()) if (g.id == gid) x = g.pattern.distanceX;
        ck(near(x, 21.0), "Enter applies a spacing change");
        sc.undo();
        for (const SketchGroup& g : sc.groups()) if (g.id == gid) x = g.pattern.distanceX;
        ck(near(x, 20.0), "as one undo step");
    }

    if (fails == 0) std::printf("scale_wheel_smoke: ALL PASS\n");
    else            std::printf("scale_wheel_smoke: %d FAILURE(S)\n", fails);
    return fails ? 1 : 0;
}
