// =====================================================================
//  tests/canvas/pattern_panel_smoke.cpp — the Pattern section of the
//  properties panel, driven through the widgets
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  What matters here is that the panel and the pattern cannot disagree:
//    - the section appears only when the selection IS a pattern group;
//    - it opens showing the pattern's own values;
//    - typing in it re-derives the instances, in one undo;
//    - a refused value leaves both the pattern and the control as they
//      were, rather than showing a number the geometry does not have;
//    - a count reads "per side" exactly when its axis is symmetric.
#include <QApplication>
#include <QContextMenuEvent>
#include <QMenu>
#include <QTimer>
#include <QMessageBox>
#include <QPushButton>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QLabel>
#include <QSpinBox>
#include <QStandardPaths>

#include "sketchcanvas.h"
#include "sketchpropertieswidget.h"

#include <hobbycad/sketch/deform.h>
#include <hobbycad/sketch/pattern.h>
#include <hobbycad/sketch/property_schema.h>

#include <cmath>
#include <cstdio>

using namespace hobbycad;
static int fails = 0;
static void ck(bool ok, const char* what)
{
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++fails;
}
static bool near(double a, double b, double eps = 1e-9) { return std::fabs(a - b) <= eps; }

/// Press and release at a world point, optionally holding Ctrl.
static void clickAt(SketchCanvas& canvas, const QPointF& world, bool ctrl = false)
{
    const QPointF at(canvas.toScreen(world));
    const Qt::KeyboardModifiers mods = ctrl ? Qt::ControlModifier : Qt::NoModifier;
    QMouseEvent move(QEvent::MouseMove, at, canvas.mapToGlobal(at), Qt::NoButton,
                     Qt::NoButton, mods);
    QCoreApplication::sendEvent(&canvas, &move);
    QMouseEvent press(QEvent::MouseButtonPress, at, canvas.mapToGlobal(at), Qt::LeftButton,
                      Qt::LeftButton, mods);
    QCoreApplication::sendEvent(&canvas, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, at, canvas.mapToGlobal(at), Qt::LeftButton,
                        Qt::NoButton, mods);
    QCoreApplication::sendEvent(&canvas, &release);
}

static void pressKey(SketchCanvas& canvas, int key)
{
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
    QCoreApplication::sendEvent(&canvas, &press);
}

static int patternGroups(const SketchCanvas& canvas)
{
    int n = 0;
    for (const SketchGroup& g : canvas.groups()) if (g.hasPattern) ++n;
    return n;
}

/// The Pattern group box, or null.
static QGroupBox* patternBox(SketchPropertiesWidget* panel)
{
    for (QGroupBox* box : panel->findChildren<QGroupBox*>()) {
        // The collapsible header prefixes a disclosure triangle.
        if (box->title().endsWith(QStringLiteral("Pattern"))) return box;
    }
    return nullptr;
}

/// The widget on the form row whose label starts with `prefix`.
static QWidget* rowField(QGroupBox* box, const QString& prefix)
{
    for (QFormLayout* form : box->findChildren<QFormLayout*>()) {
        for (int i = 0; i < form->rowCount(); ++i) {
            QLayoutItem* labelItem = form->itemAt(i, QFormLayout::LabelRole);
            QLayoutItem* fieldItem = form->itemAt(i, QFormLayout::FieldRole);
            if (!labelItem || !fieldItem) continue;
            auto* label = qobject_cast<QLabel*>(labelItem->widget());
            if (label && label->text().startsWith(prefix)) return fieldItem->widget();
        }
    }
    return nullptr;
}

static int instanceCount(const SketchCanvas& canvas)
{
    int n = 0;
    for (const SketchEntity& e : canvas.entities()) if (e.patternSourceId >= 0) ++n;
    return n;
}

int main(int argc, char** argv)
{
    // Its own settings, so the run neither reads nor writes the person's
    // own collapse state for this section.
    QStandardPaths::setTestModeEnabled(true);
    QApplication app(argc, argv);
    std::printf("pattern panel\n");

    SketchCanvas canvas;
    SketchPropertiesWidget panel;
    panel.setSketchCanvas(&canvas);

    QGroupBox* box = patternBox(&panel);
    ck(box != nullptr, "the panel has a Pattern section");
    if (!box) { std::printf("pattern_panel_smoke: %d FAILURE(S)\n", ++fails); return 1; }
    ck(!box->isVisibleTo(&panel), "and it is hidden when nothing is selected");

    // A line, selected, then patterned.
    SketchEntity source(sketch::createLine(1, QPointF(0, 0), QPointF(10, 0)));
    canvas.setSketchContents({source}, {}, {});
    canvas.selectEntity(1, false);
    sketch::RectPatternDef def;
    def.countX = 3;
    def.distanceX = 25.0;
    ck(canvas.createRectPattern(def), "a 3-wide pattern is created");
    ck(instanceCount(canvas) == 2, "two instances beside the source");

    // Selecting the whole group is what makes the section appear.
    int patternGroupId = -1;
    for (const SketchGroup& g : canvas.groups())
        if (g.kind == sketch::GroupKind::Pattern) patternGroupId = g.id;
    ck(patternGroupId >= 0, "a Pattern group exists");
    if (patternGroupId >= 0) {
        const SketchGroup* g = canvas.groupById(patternGroupId);
        canvas.clearSelection();
        for (int id : g->entityIds) canvas.selectEntity(id, true);
    }
    ck(canvas.selectedWholeGroupId() == patternGroupId,
       "selecting every member selects the group");
    ck(box->isVisibleTo(&panel), "the Pattern section shows for that selection");

    auto* countX = qobject_cast<QSpinBox*>(rowField(box, QStringLiteral("Count across")));
    auto* spacingX =
        qobject_cast<QDoubleSpinBox*>(rowField(box, QStringLiteral("Spacing across")));
    auto* dirX = qobject_cast<QComboBox*>(rowField(box, QStringLiteral("Across runs")));
    auto* typeX = qobject_cast<QComboBox*>(rowField(box, QStringLiteral("Across measures")));
    ck(countX && spacingX && dirX && typeX, "its controls are the typed ones");
    if (!(countX && spacingX && dirX && typeX)) {
        std::printf("pattern_panel_smoke: %d FAILURE(S)\n", ++fails);
        return 1;
    }

    ck(countX->value() == 3 && std::fabs(spacingX->value() - 25.0) < 1e-9,
       "and they open showing the pattern's own values");

    // Typing a bigger count must add instances.
    countX->setValue(5);
    ck(instanceCount(canvas) == 4, "raising the count adds instances");
    // And a smaller one must remove them again.
    countX->setValue(2);
    ck(instanceCount(canvas) == 1, "lowering it removes them");

    // A spacing may be negative: rigid overlap is a person's choice.
    spacingX->setValue(-5.0);
    const SketchGroup* g = canvas.groupById(patternGroupId);
    ck(g && std::fabs(g->pattern.distanceX + 5.0) < 1e-9,
       "a negative spacing is accepted, not clamped");

    // Symmetric counts per side, and the control says so.
    dirX->setCurrentIndex(static_cast<int>(sketch::PatternDirection::Symmetric));
    g = canvas.groupById(patternGroupId);
    ck(g && g->pattern.directionX == sketch::PatternDirection::Symmetric,
       "the direction list reaches the pattern");
    ck(instanceCount(canvas) == 4, "symmetric count 2 -> 4 instances either side");
    ck(countX->suffix().contains(QStringLiteral("per side")),
       "and the count now reads per side");

    // An extent axis needs two instances; asking for one is refused, and
    // the pattern must be left exactly as it was.
    dirX->setCurrentIndex(static_cast<int>(sketch::PatternDirection::Positive));
    countX->setValue(1);
    const int before = instanceCount(canvas);
    typeX->setCurrentIndex(static_cast<int>(sketch::PatternDistance::Extent));
    g = canvas.groupById(patternGroupId);
    ck(g && g->pattern.distanceTypeX == sketch::PatternDistance::Spacing,
       "an extent axis with one instance is refused");
    ck(instanceCount(canvas) == before, "and nothing moved");
    ck(typeX->currentIndex() == static_cast<int>(sketch::PatternDistance::Spacing),
       "the control goes back, so it cannot disagree with the pattern");


    std::printf("pattern: suppressing one instance\n");
    {
        // A fresh 4-wide pattern to suppress from.
        SketchCanvas c2;
        SketchEntity src(sketch::createLine(1, QPointF(0, 0), QPointF(10, 0)));
        c2.setSketchContents({src}, {}, {});
        c2.selectEntity(1, false);
        sketch::RectPatternDef d2;
        d2.countX = 4; d2.distanceX = 25.0;
        ck(c2.createRectPattern(d2), "a 4-wide pattern");
        ck(instanceCount(c2) == 3, "three instances");

        int victim = -1;
        for (const SketchEntity& e : c2.entities())
            if (e.patternSourceId >= 0 && e.patternIx == 2) victim = e.id;
        ck(victim >= 0, "found the instance at index 2");

        ck(c2.setPatternInstanceSuppressed(victim, true), "it can be suppressed");
        // Suppressing must NOT delete it: it stays as a placeholder.
        ck(instanceCount(c2) == 3, "the instance is still there, not deleted");
        int flagged = 0;
        for (const SketchEntity& e : c2.entities()) if (e.patternSuppressed) ++flagged;
        ck(flagged == 1, "exactly one instance is marked suppressed");

        // The state lives on the GROUP, by index, so it survives a
        // regeneration that remakes every entity.
        int gid = -1;
        for (const SketchGroup& g : c2.groups())
            if (g.kind == sketch::GroupKind::Pattern) gid = g.id;
        c2.applyPatternEdit(gid, "countX", 6);
        flagged = 0;
        for (const SketchEntity& e : c2.entities()) if (e.patternSuppressed) ++flagged;
        ck(flagged == 1, "and it survives a regeneration that remade the entities");

        // Shrinking past it then growing back must not lose it.
        c2.applyPatternEdit(gid, "countX", 2);
        c2.applyPatternEdit(gid, "countX", 6);
        flagged = 0;
        for (const SketchEntity& e : c2.entities()) if (e.patternSuppressed) ++flagged;
        ck(flagged == 1, "shrinking past it and growing back is lossless");

        ck(c2.restoreAllPatternInstances(gid), "restore all works");
        flagged = 0;
        for (const SketchEntity& e : c2.entities()) if (e.patternSuppressed) ++flagged;
        ck(flagged == 0, "and nothing is suppressed afterwards");
    }


    std::printf("pattern: exploding, and scaling the master\n");
    {
        SketchCanvas c3;
        SketchEntity src(sketch::createLine(1, QPointF(0, 0), QPointF(10, 0)));
        c3.setSketchContents({src}, {}, {});
        c3.selectEntity(1, false);
        sketch::RectPatternDef d3;
        d3.countX = 4; d3.distanceX = 25.0;
        ck(c3.createRectPattern(d3), "a 4-wide pattern to scale");

        int gid = -1;
        for (const SketchGroup& g : c3.groups())
            if (g.kind == sketch::GroupKind::Pattern) gid = g.id;

        // Scaling the master scales the LAYOUT with it, so the pattern keeps
        // its proportions instead of the copies drifting from a grown source.
        ck(c3.scalePattern(gid, 2.0), "the master scales");
        const SketchGroup* g3 = c3.groupById(gid);
        ck(g3 && std::fabs(g3->pattern.distanceX - 50.0) < 1e-9,
           "the spacing doubled with it");
        double longest = 0.0;
        for (const SketchEntity& e : c3.entities())
            if (e.patternSourceId < 0 && e.points.size() == 2)
                longest = std::fabs(e.points[1].x - e.points[0].x);
        ck(std::fabs(longest - 20.0) < 1e-9, "and the source itself doubled");
        ck(!c3.scalePattern(gid, 0.0), "a factor of zero is refused");

        // Explode: the copies become real geometry held by constraints, and
        // it stops being a pattern.
        const int before = instanceCount(c3);
        ck(before == 3, "three driven instances before exploding");
        ck(c3.explodePattern(gid), "it explodes");
        ck(instanceCount(c3) == 0, "no driven instances remain");
        ck(c3.groupById(gid) == nullptr, "and it is not a pattern any more");
        int lines = 0;
        for (const SketchEntity& e : c3.entities())
            if (e.type == sketch::EntityType::Line) ++lines;
        ck(lines == 4, "the geometry is still all there, now ordinary");
        ck(c3.constraints().size() >= 3, "constraints now hold the spacing");
    }

    // =================================================================
    //  A pattern that FOLLOWS construction geometry
    // =================================================================
    //  The guide is referenced rather than owned, which is what makes two
    //  behaviors true at once: the pattern does not claim the person's
    //  geometry, and editing that geometry edits the pattern.
    std::printf("pattern panel: along a path\n");
    {
        SketchCanvas pc;
        SketchPropertiesWidget pp;
        pp.setSketchCanvas(&pc);

        SketchEntity src(sketch::createLine(1, QPointF(0, 0), QPointF(4, 0)));
        SketchEntity guide(sketch::createLine(2, QPointF(0, 0), QPointF(100, 0)));
        guide.isConstruction = true;
        SketchEntity notConstruction(sketch::createLine(3, QPointF(0, 50), QPointF(100, 50)));
        pc.setSketchContents({src, guide, notConstruction}, {}, {});

        // Nothing selected: there is no source to repeat, so it refuses.
        ck(!pc.createPathPattern(2, Point2D(20, 0)),
           "a path pattern with nothing selected is refused");

        pc.selectEntity(1, false);
        // Ordinary geometry cannot be the guide. Here the intent is
        // unambiguous, so an explanation is owed rather than silence.
        ck(!pc.createPathPattern(3, Point2D(20, 50)),
           "ordinary geometry is refused as a guide");
        // Nor can the thing being repeated also be the thing it follows.
        ck(!pc.createPathPattern(1, Point2D(2, 0)),
           "a source cannot also be the path");

        ck(pc.createPathPattern(2, Point2D(0, 0)), "clicking the construction line works");

        const SketchGroup* g = nullptr;
        for (const SketchGroup& one : pc.groups())
            if (one.hasPattern) { g = &one; break; }
        ck(g && g->patternKind == sketch::PatternKind::Path,
           "the group is a PATH pattern");
        ck(g && !g->containsEntity(2),
           "and the guide is NOT a member: referenced, not owned");
        ck(g && g->pathPattern.pathEntityIds.size() == 1
               && g->pathPattern.pathEntityIds.front() == 2,
           "the definition names the guide");
        ck(g && g->pathPattern.seed.x == 0.0 && g->pathPattern.seed.y == 0.0,
           "and the seed is where the click landed");

        int copies = 0;
        for (const SketchEntity& e : pc.entities())
            if (e.patternSourceId == 1) ++copies;
        ck(copies > 0, "instances appeared along the path");

        // One undo takes the whole pattern away, and leaves the guide: it
        // was never the pattern's to remove.
        pc.undo();
        int after = 0;
        for (const SketchEntity& e : pc.entities())
            if (e.patternSourceId == 1) ++after;
        ck(after == 0, "one undo removes every instance");
        bool guideAlive = false;
        for (const SketchEntity& e : pc.entities())
            if (e.id == 2) guideAlive = true;
        ck(guideAlive, "and the guide survives, because it was only referenced");
    }

    std::printf("pattern panel: one click picks a whole chain\n");
    {
        // Three construction lines joined end to end, plus one that merely
        // CROSSES them. Clicking one segment should take the chain and leave
        // the crossing line out, because connectivity is by coincident
        // endpoints and not by intersection.
        SketchCanvas pc;
        SketchEntity src(sketch::createLine(1, QPointF(0, -10), QPointF(4, -10)));
        SketchEntity a(sketch::createLine(2, QPointF(0, 0), QPointF(40, 0)));
        SketchEntity b(sketch::createLine(3, QPointF(40, 0), QPointF(80, 0)));
        SketchEntity c(sketch::createLine(4, QPointF(80, 0), QPointF(120, 0)));
        SketchEntity crossing(sketch::createLine(5, QPointF(60, -20), QPointF(60, 20)));
        a.isConstruction = true;
        b.isConstruction = true;
        c.isConstruction = true;
        crossing.isConstruction = true;
        pc.setSketchContents({src, a, b, c, crossing}, {}, {});
        pc.selectEntity(1, false);

        ck(pc.createPathPattern(2, Point2D(0, 0)), "clicking one segment makes a pattern");
        const SketchGroup* g = nullptr;
        for (const SketchGroup& one : pc.groups())
            if (one.hasPattern) { g = &one; break; }
        ck(g && g->pathPattern.pathEntityIds.size() == 3,
           "and takes the whole joined chain: three segments, not one");
        bool sweptIn = false;
        if (g) {
            for (int id : g->pathPattern.pathEntityIds) if (id == 5) sweptIn = true;
        }
        ck(!sweptIn,
           "the line that only CROSSES the guide is not swept in");
    }


    // =================================================================
    //  Mirror: ticking the King's directions
    // =================================================================
    //  The part with real bookkeeping in it: a direction may need a cell edge
    //  that has no line yet, or free one nothing needs any more. Regeneration
    //  cannot add entities, so the option path settles the lines, and that
    //  is what these check.
    std::printf("pattern panel: mirror directions\n");
    {
        SketchCanvas mc;
        SketchEntity src(sketch::createLine(1, QPointF(-2, -1), QPointF(2, 1)));
        mc.setSketchContents({src}, {}, {});
        mc.selectEntity(1, false);

        sketch::MirrorPatternDef def;      // defaults to east alone
        ck(mc.createMirrorPattern(def), "a mirror is created");

        int gid = -1;
        for (const SketchGroup& g : mc.groups())
            if (g.hasPattern) { gid = g.id; break; }
        ck(gid >= 0, "and it is a pattern group");

        const auto def_of = [&]() -> sketch::MirrorPatternDef {
            for (const SketchGroup& g : mc.groups())
                if (g.id == gid) return g.mirrorPattern;
            return sketch::MirrorPatternDef{};
        };
        const auto count = [&](bool construction) {
            int n = 0;
            for (const SketchEntity& e : mc.entities()) {
                if (construction ? e.isConstruction : (e.patternSourceId == 1)) ++n;
            }
            return n;
        };

        ck(count(false) == 1 && count(true) == 1,
           "one reflection and one owned axis line to start");

        // Ticking NORTH needs the top edge, which has no line yet.
        ck(mc.applyPatternOption(gid, "north", 1), "north can be ticked");
        ck(def_of().neighbors == static_cast<unsigned>(sketch::MirrorE | sketch::MirrorN),
           "and the definition records both directions");
        ck(count(false) == 2, "there are now two reflections");
        ck(count(true) == 2, "and a SECOND axis line appeared for the top edge");

        // Ticking NE needs the right and top edges, both of which already
        // exist, so no new line should appear.
        const int linesBefore = count(true);
        ck(mc.applyPatternOption(gid, "northEast", 1), "north-east can be ticked");
        ck(count(false) == 3, "a third reflection appears");
        ck(count(true) == linesBefore,
           "but NO new line, because a corner reuses the two edges that meet there");

        // Unticking north: the top edge is still needed by NE, so its line
        // must STAY. This is the case a naive implementation gets wrong.
        ck(mc.applyPatternOption(gid, "north", 0), "north can be unticked");
        ck(count(false) == 2, "back to two reflections");
        ck(count(true) == linesBefore,
           "and the top line stays, because north-east still needs that edge");

        // Unticking NE now leaves only east, so the top edge is free and its
        // line should go.
        ck(mc.applyPatternOption(gid, "northEast", 0), "north-east can be unticked");
        ck(count(false) == 1, "one reflection left");
        ck(count(true) == 1, "and the top line is gone, now that nothing needs it");
        ck(def_of().lineIds[sketch::MirrorEdgeTop] < 0,
           "with the definition no longer naming it");

        // Unticking the last direction falls back to east rather than leaving
        // a pattern with nothing in it.
        ck(mc.applyPatternOption(gid, "east", 0), "unticking the last one is accepted");
        ck(def_of().neighbors == static_cast<unsigned>(sketch::MirrorE),
           "and falls back to the single mirror east");

        // An unknown direction is refused rather than silently ignored.
        ck(!mc.applyPatternOption(gid, "sideways", 1), "a direction that is not one is refused");
    }


    std::printf("pattern panel: suppressing one mirror cell\n");
    {
        // The other way to get "only a corner": tick the edges too, then
        // suppress the ones you do not want. Not the common route (ticking
        // the corner alone is) but the machinery is shared with every other
        // pattern kind, so it should already work here, and this proves it
        // rather than assuming it.
        SketchCanvas sc;
        SketchEntity src(sketch::createLine(1, QPointF(-2, -1), QPointF(2, 1)));
        sc.setSketchContents({src}, {}, {});
        sc.selectEntity(1, false);

        sketch::MirrorPatternDef def;
        def.neighbors = sketch::MirrorE | sketch::MirrorN | sketch::MirrorNE;
        ck(sc.createMirrorPattern(def), "a mirror with two edges and a corner is made");

        int gid = -1;
        for (const SketchGroup& g : sc.groups())
            if (g.hasPattern) { gid = g.id; break; }
        ck(gid >= 0, "and it is a pattern group");

        // Find the EAST instance: index 1.
        int eastId = -1;
        int cornerId = -1;
        for (const SketchEntity& e : sc.entities()) {
            if (e.patternSourceId != 1) continue;
            if (e.patternIx == 1) eastId = e.id;
            if (e.patternIx == 2) cornerId = e.id;
        }
        ck(eastId >= 0 && cornerId >= 0, "with the east and corner cells both present");

        ck(sc.setPatternInstanceSuppressed(eastId, true), "the east cell can be suppressed");

        const auto findByIndex = [&](int ix) -> const SketchEntity* {
            for (const SketchEntity& e : sc.entities())
                if (e.patternSourceId == 1 && e.patternIx == ix) return &e;
            return nullptr;
        };
        const SketchEntity* east = findByIndex(1);
        const SketchEntity* corner = findByIndex(2);
        ck(east && east->patternSuppressed,
           "and it stays as a placeholder rather than vanishing");
        ck(corner && !corner->patternSuppressed,
           "while the corner is untouched: suppression is per CELL");

        // It survives a regeneration, because it is keyed on the index and
        // not on an entity id.
        ck(sc.applyPatternEdit(gid, "halfWidth", 9.0), "the cell can still be resized");
        east = findByIndex(1);
        ck(east && east->patternSuppressed,
           "and the suppression survives, being keyed on the index");

        ck(sc.restoreAllPatternInstances(gid), "restore all brings it back");
        east = findByIndex(1);
        ck(east && !east->patternSuppressed, "so the east cell is real again");
    }


    // =================================================================
    //  Scaling a pattern scales what each kind OWNS
    // =================================================================
    //  The version before this scaled the rectangular numbers for every kind
    //  that was not circular, so a mirror's cell and a path's spacing never
    //  moved, while a commit message said they did.
    std::printf("pattern panel: scaling what each kind owns\n");
    {
        SketchCanvas mc;
        SketchEntity src(sketch::createLine(1, QPointF(-2, -1), QPointF(2, 1)));
        mc.setSketchContents({src}, {}, {});
        mc.selectEntity(1, false);
        sketch::MirrorPatternDef def;
        def.neighbors = sketch::MirrorE | sketch::MirrorN;
        ck(mc.createMirrorPattern(def), "a mirror east and north is made");
        int gid = -1;
        for (const SketchGroup& g : mc.groups()) if (g.hasPattern) gid = g.id;
        double hw0 = 0, hh0 = 0;
        for (const SketchGroup& g : mc.groups())
            if (g.id == gid) { hw0 = g.mirrorPattern.halfWidth; hh0 = g.mirrorPattern.halfHeight; }

        // Where the east axis line sits before, to see it follow the cell.
        const auto rightLineX = [&]() {
            int lineId = -1;
            for (const SketchGroup& g : mc.groups())
                if (g.id == gid) lineId = g.mirrorPattern.lineIds[sketch::MirrorEdgeRight];
            for (const SketchEntity& e : mc.entities())
                if (e.id == lineId && !e.points.empty()) return e.points[0].x;
            return 0.0;
        };
        const double lineBefore = rightLineX();

        ck(mc.scalePattern(gid, 2.0), "the mirror can be scaled");
        double hw1 = 0, hh1 = 0;
        for (const SketchGroup& g : mc.groups())
            if (g.id == gid) { hw1 = g.mirrorPattern.halfWidth; hh1 = g.mirrorPattern.halfHeight; }
        ck(near(hw1, hw0 * 2.0) && near(hh1, hh0 * 2.0),
           "the mirror's CELL scales with it, not the unused rectangular numbers");
        ck(rightLineX() > lineBefore + 1e-6,
           "and its east axis line moves out with the cell");

        // The axis lines must still be axis lines: construction, owned, and
        // not counted as geometry being mirrored.
        int reflections = 0;
        for (const SketchEntity& e : mc.entities())
            if (e.patternSourceId == 1) ++reflections;
        ck(reflections == 2,
           "still exactly two reflections: the axis lines were not scaled AS sources");

        mc.undo();
        double hw2 = 0;
        for (const SketchGroup& g : mc.groups()) if (g.id == gid) hw2 = g.mirrorPattern.halfWidth;
        ck(near(hw2, hw0), "and one undo puts the cell back");
    }

    {
        // A path pattern: the spacing scales, the PATH does not. Aaron:
        // "geometry scales and the spacing too", and scaling "does not
        // stretch the path".
        SketchCanvas pc;
        SketchEntity src(sketch::createLine(1, QPointF(0, -10), QPointF(4, -10)));
        SketchEntity guide(sketch::createLine(2, QPointF(0, 0), QPointF(200, 0)));
        guide.isConstruction = true;
        pc.setSketchContents({src, guide}, {}, {});
        pc.selectEntity(1, false);
        ck(pc.createPathPattern(2, Point2D(0, 0)), "a path pattern is made");
        int gid = -1;
        for (const SketchGroup& g : pc.groups()) if (g.hasPattern) gid = g.id;
        double sp0 = 0;
        for (const SketchGroup& g : pc.groups()) if (g.id == gid) sp0 = g.pathPattern.spacing;

        ck(pc.scalePattern(gid, 2.0), "the path pattern can be scaled");
        double sp1 = 0;
        for (const SketchGroup& g : pc.groups()) if (g.id == gid) sp1 = g.pathPattern.spacing;
        ck(near(sp1, sp0 * 2.0), "its SPACING scales with the geometry");

        bool pathUntouched = false;
        for (const SketchEntity& e : pc.entities()) {
            if (e.id != 2 || e.points.size() < 2) continue;
            pathUntouched = near(e.points[0].x, 0.0) && near(e.points[1].x, 200.0)
                            && near(e.points[0].y, 0.0) && near(e.points[1].y, 0.0);
        }
        ck(pathUntouched, "and the path it follows does not move or stretch at all");
    }

    {
        // Explode must not chain a mirror's axis lines into the constraints:
        // the copies would be pinned to a line that is about to become
        // ordinary construction.
        SketchCanvas ec;
        SketchEntity src(sketch::createLine(1, QPointF(-2, -1), QPointF(2, 1)));
        ec.setSketchContents({src}, {}, {});
        ec.selectEntity(1, false);
        sketch::MirrorPatternDef def;
        def.neighbors = sketch::MirrorE | sketch::MirrorN;
        ec.createMirrorPattern(def);
        int gid = -1;
        std::vector<int> axisLines;
        for (const SketchGroup& g : ec.groups()) {
            if (!g.hasPattern) continue;
            gid = g.id;
            for (int id : g.mirrorPattern.lineIds) if (id >= 0) axisLines.push_back(id);
        }
        ck(ec.explodePattern(gid), "a mirror can be exploded");
        bool lineConstrained = false;
        for (const SketchConstraint& c : ec.constraints())
            for (int id : c.entityIds)
                for (int line : axisLines) if (id == line) lineConstrained = true;
        ck(!lineConstrained, "and no constraint ties a copy to an axis line");
    }

    // =================================================================
    //  Radial mirror: made on the canvas, deformation switched, undone
    // =================================================================
    std::printf("pattern panel: radial mirror\n");
    {
        SketchCanvas rc;
        SketchEntity src(sketch::createRectangle(1, QPointF(12, 1), QPointF(18, 4)));
        rc.setSketchContents({src}, {}, {});
        rc.selectEntity(1, false);
        ck(rc.createRadialMirrorPattern(Point2D(0.0, 0.0)), "a radial mirror is created");

        int gid = -1;
        for (const SketchGroup& g : rc.groups())
            if (g.hasPattern && g.patternKind == sketch::PatternKind::RadialMirror) gid = g.id;
        ck(gid >= 0, "as a radial mirror pattern group");
        const auto group = [&]() -> const SketchGroup* {
            for (const SketchGroup& g : rc.groups()) if (g.id == gid) return &g;
            return nullptr;
        };
        const auto instances = [&](sketch::EntityType* firstType) {
            int n = 0;
            for (const SketchEntity& e : rc.entities()) {
                if (e.patternSourceId != 1) continue;
                if (firstType && n == 0) *firstType = e.type;
                ++n;
            }
            return n;
        };
        sketch::EntityType type = sketch::EntityType::Point;
        ck(instances(&type) == 1 && type == sketch::EntityType::Rectangle,
           "the default neighbor, counter-clockwise, is one reflected rectangle: a ray bends nothing");
        ck(group() && group()->radialMirrorPattern.neighbors
                          == static_cast<unsigned>(sketch::MirrorN),
           "and it is the counter-clockwise one");

        // Outward crosses an arc, which deformation (on by default) bends.
        // Ticked before the default is unticked: unticking the only direction
        // falls back to the default rather than leaving the pattern empty.
        ck(rc.applyPatternOption(gid, "outward", 1)
               && rc.applyPatternOption(gid, "counterclockwise", 0),
           "the outward neighbor can be chosen instead");
        ck(instances(nullptr) == 4, "deformed by default: the rectangle's outward neighbor is four pieces");

        // Switching deformation off must not pour a rectangle into the arcs
        // left over from the deformed build.
        ck(rc.applyPatternOption(gid, "allowDeformation", 0), "deformation can be switched off");
        ck(instances(&type) == 1 && type == sketch::EntityType::Rectangle,
           "and the neighbor becomes ONE rectangle, not four arcs holding its points");

        // Every instance must be a member after an undo and a redo.
        ck(rc.applyPatternOption(gid, "clockwise", 1), "a second neighbor can be ticked");
        ck(instances(nullptr) == 2, "adding its instance");
        rc.undo();
        ck(instances(nullptr) == 1, "one undo takes it away again");
        rc.redo();
        bool allMembers = instances(nullptr) == 2 && group() != nullptr;
        for (const SketchEntity& e : rc.entities())
            if (e.patternSourceId == 1 && group() && !group()->containsEntity(e.id))
                allMembers = false;
        ck(allMembers, "and after a redo the group lists every instance it has");

        SketchCanvas bad;
        SketchEntity around(sketch::createRectangle(1, QPointF(-5, -5), QPointF(5, 5)));
        bad.setSketchContents({around}, {}, {});
        bad.selectEntity(1, false);
        ck(!bad.createRadialMirrorPattern(Point2D(0.0, 0.0)) && bad.groups().isEmpty(),
           "a center inside the geometry is refused and leaves nothing behind");
    }

    // =================================================================
    //  Starting a pattern: preselect, or collect inside the tool
    // =================================================================
    //  Aaron, 2026-09-21: the user preselects "only the geometry to be
    //  mirrored", for every kind. Choosing a variant with geometry selected
    //  makes the pattern; with nothing selected, clicks collect and Enter or
    //  a click on empty space makes it. A click never creates on its own.
    std::printf("pattern tool: starting a pattern\n");
    {
        SketchCanvas pre;
        pre.resize(800, 600);
        pre.show();
        SketchEntity a(sketch::createLine(1, QPointF(0, 0), QPointF(10, 0)));
        SketchEntity b(sketch::createLine(2, QPointF(0, 5), QPointF(10, 5)));
        pre.setSketchContents({a, b}, {}, {});
        pre.selectEntity(1, false);
        pre.selectEntity(2, true);
        pre.setActiveTool(SketchTool::Pattern);
        pre.setCreationMode(CreationMode::PatternMirror);
        ck(patternGroups(pre) == 0,
           "geometry selected first: Mirror waits for its axis, a line or Enter");
        pressKey(pre, Qt::Key_Return);
        int instances = 0;
        for (const SketchEntity& e : pre.entities()) if (e.patternSourceId >= 0) ++instances;
        ck(patternGroups(pre) == 1 && instances == 2,
           "and Enter mirrors ALL of it about a fitted axis");

        pre.setCreationMode(CreationMode::PatternRectangular);
        ck(patternGroups(pre) == 1,
           "with that pattern still selected, another variant makes no pattern of a pattern");

        SketchCanvas in;
        in.resize(800, 600);
        in.show();
        SketchEntity c(sketch::createLine(1, QPointF(0, 0), QPointF(10, 0)));
        SketchEntity d(sketch::createLine(2, QPointF(0, 5), QPointF(10, 5)));
        in.setSketchContents({c, d}, {}, {});
        in.setActiveTool(SketchTool::Pattern);
        in.setCreationMode(CreationMode::PatternMirror);
        ck(patternGroups(in) == 0, "nothing selected: choosing Mirror makes nothing yet");
        clickAt(in, QPointF(5, 0));
        ck(patternGroups(in) == 0 && in.selectedEntityIds().size() == 1,
           "a click inside the tool collects rather than creates");
        clickAt(in, QPointF(5, 5), true);
        ck(patternGroups(in) == 0 && in.selectedEntityIds().size() == 2,
           "and Ctrl-click adds to what is collected");
        pressKey(in, Qt::Key_Return);
        instances = 0;
        for (const SketchEntity& e : in.entities()) if (e.patternSourceId >= 0) ++instances;
        ck(patternGroups(in) == 1 && instances == 2, "Enter makes the mirror from both");

        SketchCanvas empty;
        empty.resize(800, 600);
        empty.show();
        SketchEntity f(sketch::createLine(1, QPointF(0, 0), QPointF(10, 0)));
        empty.setSketchContents({f}, {}, {});
        empty.setActiveTool(SketchTool::Pattern);
        empty.setCreationMode(CreationMode::PatternRectangular);
        clickAt(empty, QPointF(5, 0));
        clickAt(empty, QPointF(60, 60));
        ck(patternGroups(empty) == 1, "a click on empty space finishes it too");

        SketchCanvas radial;
        radial.resize(800, 600);
        radial.show();
        SketchEntity g(sketch::createRectangle(1, QPointF(12, 1), QPointF(18, 4)));
        radial.setSketchContents({g}, {}, {});
        radial.selectEntity(1, false);
        radial.setActiveTool(SketchTool::Pattern);
        radial.setCreationMode(CreationMode::PatternRadialMirror);
        ck(patternGroups(radial) == 0,
           "a preselected radial mirror waits for its center");
        clickAt(radial, QPointF(0, 0));
        ck(patternGroups(radial) == 1, "and the center click makes it");
    }

    // =================================================================
    //  Adopting existing geometry as the mirror's axis
    // =================================================================
    std::printf("pattern tool: adopted mirror axes\n");
    {
        const auto groupOf = [](const SketchCanvas& c) -> const SketchGroup* {
            for (const SketchGroup& g : c.groups()) if (g.hasPattern) return &g;
            return nullptr;
        };

        // Mirror across an existing line, which then drives it.
        SketchCanvas ml;
        ml.resize(800, 600);
        ml.show();
        SketchEntity src(sketch::createLine(1, QPointF(0, 0), QPointF(10, 0)));
        SketchEntity axis(sketch::createLine(2, QPointF(20, -10), QPointF(20, 10)));
        axis.isConstruction = true;
        ml.setSketchContents({src, axis}, {}, {});
        ml.selectEntity(1, false);
        ml.setActiveTool(SketchTool::Pattern);
        ml.setCreationMode(CreationMode::PatternMirror);
        clickAt(ml, QPointF(20, 5));
        const SketchGroup* mg = groupOf(ml);
        ck(mg && mg->mirrorPattern.axisLineId == 2, "clicking a line adopts it as the axis");
        ck(mg && mg->mirrorPattern.lineIds[sketch::MirrorEdgeRight] < 0 && !mg->containsEntity(2),
           "and it is referenced, not owned: no axis line of the pattern's own");
        const auto copyStartX = [&]() {
            for (const SketchEntity& e : ml.entities())
                if (e.patternSourceId == 1) return e.points[0].x;
            return -999.0;
        };
        ck(std::fabs(copyStartX() - 40.0) < 1e-6, "the copy lies across that line");
        ml.applyPointEdit(2, 0, Point3(30.0, -10.0, 0.0));
        ml.applyPointEdit(2, 1, Point3(30.0, 10.0, 0.0));
        ck(std::fabs(copyStartX() - 60.0) < 1e-6, "and moving the line moves the mirror");

        // Radial: an existing circle as the edge to mirror across.
        SketchCanvas ra;
        ra.resize(800, 600);
        ra.show();
        SketchEntity rect(sketch::createRectangle(1, QPointF(12, 1), QPointF(18, 4)));
        SketchEntity ring(sketch::createCircle(2, QPointF(0, 0), 25.0));
        ring.isConstruction = true;
        ra.setSketchContents({rect, ring}, {}, {});
        ra.selectEntity(1, false);
        ra.setActiveTool(SketchTool::Pattern);
        ra.setCreationMode(CreationMode::PatternRadialMirror);
        clickAt(ra, QPointF(0, 25));
        const SketchGroup* rg = groupOf(ra);
        ck(rg && rg->radialMirrorPattern.axisArcId == 2
               && rg->radialMirrorPattern.axisEdge == sketch::MirrorEdgeRight
               && std::fabs(rg->radialMirrorPattern.outerRadius - 25.0) < 1e-9
               && rg->radialMirrorPattern.neighbors == static_cast<unsigned>(sketch::MirrorE),
           "clicking a circle around the geometry adopts it as the outer edge, mirrored across");

        SketchCanvas cut;
        cut.resize(800, 600);
        cut.show();
        SketchEntity rect2(sketch::createRectangle(1, QPointF(12, 1), QPointF(18, 4)));
        SketchEntity through(sketch::createCircle(2, QPointF(0, 0), 15.0));
        cut.setSketchContents({rect2, through}, {}, {});
        cut.selectEntity(1, false);
        cut.setActiveTool(SketchTool::Pattern);
        cut.setCreationMode(CreationMode::PatternRadialMirror);
        clickAt(cut, QPointF(0, 15));
        ck(patternGroups(cut) == 0, "a circle through the geometry is refused");

        // A point: the center, and it drives the center.
        SketchCanvas pc2;
        pc2.resize(800, 600);
        pc2.show();
        SketchEntity rect3(sketch::createRectangle(1, QPointF(12, 1), QPointF(18, 4)));
        SketchEntity pivot(sketch::createPoint(2, QPointF(0, 0)));
        pc2.setSketchContents({rect3, pivot}, {}, {});
        pc2.selectEntity(1, false);
        pc2.setActiveTool(SketchTool::Pattern);
        pc2.setCreationMode(CreationMode::PatternRadialMirror);
        clickAt(pc2, QPointF(0, 0));
        const SketchGroup* pg = groupOf(pc2);
        ck(pg && pg->radialMirrorPattern.centerPointId == 2, "clicking a point adopts it as the center");
        pc2.applyPointEdit(2, 0, Point3(-2.0, -1.0, 0.0));
        pg = groupOf(pc2);
        ck(pg && std::fabs(pg->radialMirrorPattern.center.x + 2.0) < 1e-9
               && std::fabs(pg->radialMirrorPattern.center.y + 1.0) < 1e-9,
           "and moving the point moves the center");

        // A point on an arc means the arc.
        SketchCanvas on;
        on.resize(800, 600);
        on.show();
        SketchEntity rect4(sketch::createRectangle(1, QPointF(12, 1), QPointF(18, 4)));
        SketchEntity ring2(sketch::createCircle(2, QPointF(0, 0), 25.0));
        SketchEntity mid(sketch::createPoint(3, QPointF(0, 0)));
        on.setSketchContents({rect4, ring2, mid}, {}, {});
        on.selectEntity(1, false);
        on.setActiveTool(SketchTool::Pattern);
        on.setCreationMode(CreationMode::PatternRadialMirror);
        clickAt(on, QPointF(0, 0));
        const SketchGroup* og = groupOf(on);
        ck(og && og->radialMirrorPattern.axisArcId == 2 && og->radialMirrorPattern.centerPointId < 0,
           "a point on a circle's center adopts the circle rather than the point");
    }

    // =================================================================
    //  Flipping one instance
    // =================================================================
    std::printf("pattern: per-instance flip\n");
    {
        SketchCanvas fl;
        SketchEntity src(sketch::createLine(1, QPointF(0, 0), QPointF(4, 2)));
        fl.setSketchContents({src}, {}, {});
        fl.selectEntity(1, false);
        sketch::RectPatternDef def;
        def.countX = 3;
        def.distanceX = 20.0;
        fl.createRectPattern(def);
        const auto second = [&]() -> const SketchEntity* {
            for (const SketchEntity& e : fl.entities())
                if (e.patternSourceId == 1 && e.patternIx == 1) return &e;
            return nullptr;
        };
        const auto at = [&](int i) {
            const SketchEntity* e = second();
            return e ? QPointF(e->points[i].x, e->points[i].y) : QPointF(-999, -999);
        };
        ck(std::fabs(at(0).x() - 20.0) < 1e-9 && std::fabs(at(0).y()) < 1e-9,
           "unflipped, the second instance is the source moved over");

        ck(fl.setPatternInstanceFlip(second()->id, sketch::PatternFlipHorizontal),
           "an instance can be flipped horizontally");
        ck(std::fabs(at(0).x() - 24.0) < 1e-9 && std::fabs(at(0).y()) < 1e-9
               && std::fabs(at(1).x() - 20.0) < 1e-9 && std::fabs(at(1).y() - 2.0) < 1e-9,
           "left and right swap about its own pivot");
        fl.setPatternInstanceFlip(second()->id, sketch::PatternFlipVertical);
        ck(std::fabs(at(0).x() - 20.0) < 1e-9 && std::fabs(at(0).y() - 2.0) < 1e-9,
           "vertically, top and bottom swap");
        fl.setPatternInstanceFlip(second()->id, sketch::PatternFlipBoth);
        ck(std::fabs(at(0).x() - 24.0) < 1e-9 && std::fabs(at(0).y() - 2.0) < 1e-9,
           "both ways, it is turned half round");
        ck(fl.patternInstanceFlip(second()->id) == sketch::PatternFlipBoth,
           "and the canvas reports the flip it holds");
        int others = 0;
        for (const SketchEntity& e : fl.entities())
            if (e.patternSourceId == 1 && e.patternIx == 2 && std::fabs(e.points[0].x - 40.0) < 1e-9)
                ++others;
        ck(others == 1, "the other instances are untouched");
        fl.undo();
        ck(fl.patternInstanceFlip(second()->id) == sketch::PatternFlipVertical,
           "one undo steps back one flip");
    }

    // =================================================================
    //  A deformation method registered from outside, as a plug-in would
    // =================================================================
    std::printf("pattern: a registered deformation method\n");
    {
        sketch::DeformMethod lift;
        lift.key = "test.lift";
        lift.label = "Lift";
        lift.kinds = {sketch::PatternKind::Circular};
        lift.pointMap = [](const sketch::DeformContext& ctx, const Point2D& in, Point2D& out) {
            // Carried to the instance's seat, then lifted: enough to see that
            // the context arrived and the method ran.
            out = Point2D(in.x + ctx.place->offset.x, in.y + ctx.place->offset.y + 100.0);
            return true;
        };
        sketch::registerDeformMethod(lift);

        SketchCanvas mc;
        SketchEntity src(sketch::createLine(1, QPointF(40, -1), QPointF(40, 1)));
        mc.setSketchContents({src}, {}, {});
        mc.selectEntity(1, false);
        mc.createCircPattern(sketch::CircPatternDef{}, false);
        int gid = -1;
        for (const SketchGroup& g : mc.groups()) if (g.hasPattern) gid = g.id;
        const std::vector<std::string> keys =
            sketch::choiceKeys("deformation", sketch::PatternKind::Circular);
        int liftIndex = -1;
        for (std::size_t i = 0; i < keys.size(); ++i)
            if (keys[i] == "test.lift") liftIndex = static_cast<int>(i);
        ck(liftIndex > 0, "the new method is offered for a circular pattern");
        ck(mc.applyPatternOption(gid, "deformation", liftIndex), "and can be chosen");
        bool lifted = false;
        bool anyLine = false;
        for (const SketchEntity& e : mc.entities()) {
            if (e.patternSourceId != 1) continue;
            if (e.type == sketch::EntityType::Spline && e.points.front().y > 90.0) lifted = true;
            if (e.type == sketch::EntityType::Line) anyLine = true;
        }
        ck(lifted && !anyLine, "the instances are built by it, through its point map");
        ck(mc.applyPatternOption(gid, "deformation", 0), "None puts it back to rigid");
        anyLine = false;
        for (const SketchEntity& e : mc.entities())
            if (e.patternSourceId == 1 && e.type == sketch::EntityType::Line) anyLine = true;
        ck(anyLine, "and the instances are congruent copies again");
    }

    // =================================================================
    //  Instances follow their source when the source is edited
    // =================================================================
    std::printf("pattern: instances follow an edited source\n");
    {
        SketchCanvas fc;
        SketchEntity src(sketch::createLine(1, QPointF(0, 0), QPointF(10, 0)));
        fc.setSketchContents({src}, {}, {});
        fc.selectEntity(1, false);
        ck(fc.createMirrorPattern(sketch::MirrorPatternDef{}), "a mirror to follow");
        const auto copyEnd = [&]() {
            for (const SketchEntity& e : fc.entities())
                if (e.patternSourceId == 1 && e.points.size() > 1) return e.points[1].y;
            return -999.0;
        };
        const double before = copyEnd();
        fc.applyPointEdit(1, 1, Point3(10.0, 4.0, 0.0));
        ck(std::fabs(copyEnd() - before - 4.0) < 1e-6,
           "moving the source's end moves the mirrored copy's end the same way");

        // A deformed pattern is rebuilt by that same pass; undoing its
        // creation afterward must still take every piece away.
        SketchCanvas dc;
        SketchEntity rect(sketch::createRectangle(1, QPointF(12, 1), QPointF(18, 4)));
        dc.setSketchContents({rect}, {}, {});
        dc.selectEntity(1, false);
        dc.createRadialMirrorPattern(Point2D(0.0, 0.0));
        int dgid = -1;
        for (const SketchGroup& g : dc.groups()) if (g.hasPattern) dgid = g.id;
        dc.applyPatternOption(dgid, "outward", 1);      // four deformed pieces
        dc.applyPointEdit(1, 0, Point3(12.5, 1.0, 0.0)); // a solve rebuilds them
        dc.undo();                                       // the edit
        dc.undo();                                       // ticking outward
        dc.undo();                                       // the pattern itself
        ck(dc.entities().size() == 1 && dc.groups().isEmpty(),
           "undoing a deformed pattern after solves leaves no stray pieces");
    }

    // =================================================================
    //  The pattern tool's rectangular default does not overlap
    // =================================================================
    std::printf("pattern: the tool's default spacing clears the source\n");
    {
        SketchCanvas dc;
        SketchEntity box(sketch::createRectangle(1, QPointF(0, 0), QPointF(60, 25)));
        dc.setSketchContents({box}, {}, {});
        dc.selectEntity(1, false);
        const sketch::RectPatternDef def = dc.defaultRectPattern();
        ck(near(def.distanceX, 70.0) && near(def.distanceY, 35.0),
           "the selection's own extent plus the 10 mm gap");
        ck(dc.createRectPattern(def), "a pattern made with it");
        // Every instance clear of the source: its left edge past the
        // source's right edge.
        bool apart = instanceCount(dc) > 0;
        for (const SketchEntity& e : dc.entities()) {
            if (e.patternSourceId < 0) continue;
            double left = 1e300;
            for (const Point3& p : e.points) left = std::min(left, p.x);
            if (left < 60.0) apart = false;
        }
        ck(apart, "and its instances stand clear of the source");
    }

    // =================================================================
    //  Resizing the master keeps the spacing
    // =================================================================
    std::printf("pattern: resizing the master keeps the spacing\n");
    {
        SketchCanvas rc;
        SketchEntity box(sketch::createRectangle(1, QPointF(0, 0), QPointF(30, 10)));
        rc.setSketchContents({box}, {}, {});
        rc.selectEntity(1, false);
        ck(rc.createRectPattern(rc.defaultRectPattern()), "a pattern of a 30 x 10 source");
        int gid = -1;
        for (const SketchGroup& g : rc.groups()) if (g.hasPattern) gid = g.id;
        ck(gid >= 0 && near(rc.groupById(gid)->pattern.distanceX, 40.0), "spaced 40 across");
        // Drag the rectangle's far corner out to 50: the spacing follows, so
        // the 10 mm gap survives the resize.
        rc.applyPointEdit(1, 1, Point3(50.0, 10.0, 0.0));
        ck(gid >= 0 && near(rc.groupById(gid)->pattern.distanceX, 60.0),
           "widening the master to 50 widens the spacing to 60");
        bool clear = instanceCount(rc) > 0;
        for (const SketchEntity& e : rc.entities()) {
            if (e.patternSourceId < 0) continue;
            double left = 1e300;
            for (const Point3& p : e.points) left = std::min(left, p.x);
            if (left < 50.0) clear = false;
        }
        ck(clear, "so the instances still stand clear of it");
        // Pinned, the spacing is the number typed and the instances close in.
        ck(rc.applyPatternOption(gid, "keepSpacingOnResize", 0), "the setting can be switched off");
        rc.applyPointEdit(1, 1, Point3(80.0, 10.0, 0.0));
        ck(near(rc.groupById(gid)->pattern.distanceX, 60.0), "pinned, a resize leaves it alone");
    }

    // =================================================================
    //  Each kind shows its own rows, not the rectangular ones
    // =================================================================
    std::printf("pattern: the section follows the pattern's kind\n");
    {
        // The row labeled `text` that is actually on screen, or null: the
        // rectangular page stays in the box while hidden.
        const auto shownRow = [](QGroupBox* b, SketchPropertiesWidget* p,
                                 const QString& text) -> QWidget* {
            for (QFormLayout* form : b->findChildren<QFormLayout*>()) {
                for (int i = 0; i < form->rowCount(); ++i) {
                    QLayoutItem* l = form->itemAt(i, QFormLayout::LabelRole);
                    QLayoutItem* f = form->itemAt(i, QFormLayout::FieldRole);
                    if (!l || !f) continue;
                    auto* label = qobject_cast<QLabel*>(l->widget());
                    if (label && label->text().startsWith(text) && f->widget()
                        && f->widget()->isVisibleTo(p))
                        return f->widget();
                }
            }
            return nullptr;
        };
        const auto selectGroup = [](SketchCanvas& c) {
            int id = -1;
            for (const SketchGroup& g : c.groups()) if (g.hasPattern) id = g.id;
            c.clearSelection();
            if (const SketchGroup* g = c.groupById(id))
                for (int e : g->entityIds) c.selectEntity(e, true);
            return id;
        };
        const auto labelOf = [](const sketch::PropertyField& f) {
            const QString text = QString::fromUtf8(f.label.source);
            return f.label.number > 0 ? text.arg(f.label.number) : text;
        };

        SketchCanvas cc;
        SketchPropertiesWidget cp;
        cp.setSketchCanvas(&cc);
        QGroupBox* cbox = patternBox(&cp);
        SketchEntity src(sketch::createLine(1, QPointF(40, -1), QPointF(40, 1)));
        cc.setSketchContents({src}, {}, {});
        cc.selectEntity(1, false);
        ck(cc.createCircPattern(sketch::CircPatternDef{}, false), "a circular pattern");
        const int cgid = selectGroup(cc);
        ck(cbox && cbox->isVisibleTo(&cp), "its Pattern section shows");
        ck(cbox && !shownRow(cbox, &cp, QStringLiteral("Count across")),
           "without the rectangular rows");
        bool allShown = cbox != nullptr;
        if (cbox)
            for (const sketch::PropertyField& f : sketch::patternFieldsFor(*cc.groupById(cgid)))
                if (!shownRow(cbox, &cp, labelOf(f))) allShown = false;
        ck(allShown, "and with every row the library lists for a circular pattern");
        sketch::PropertyField countField;
        for (const sketch::PropertyField& f : sketch::patternFieldsFor(*cc.groupById(cgid)))
            if (f.key == "count") countField = f;
        auto* count = cbox ? qobject_cast<QSpinBox*>(shownRow(cbox, &cp, labelOf(countField)))
                           : nullptr;
        ck(count && count->value() == cc.groupById(cgid)->circPattern.count,
           "its count shows the pattern's own");
        if (count) count->setValue(4);
        ck(cc.groupById(cgid)->circPattern.count == 4, "and typing there sets it");

        // A mirror has flags; a tick must reach the definition.
        SketchCanvas mc;
        SketchPropertiesWidget mp;
        mp.setSketchCanvas(&mc);
        QGroupBox* mbox = patternBox(&mp);
        SketchEntity line(sketch::createLine(1, QPointF(0, 0), QPointF(10, 0)));
        mc.setSketchContents({line}, {}, {});
        mc.selectEntity(1, false);
        ck(mc.createMirrorPattern(sketch::MirrorPatternDef{}), "a mirror pattern");
        const int mgid = selectGroup(mc);
        ck(mbox && !shownRow(mbox, &mp, QStringLiteral("Count across")),
           "the mirror shows no rectangular rows either");
        sketch::PropertyField north;
        for (const sketch::PropertyField& f : sketch::patternFieldsFor(*mc.groupById(mgid)))
            if (f.key == "north") north = f;
        auto* tick = mbox ? qobject_cast<QCheckBox*>(shownRow(mbox, &mp, labelOf(north)))
                          : nullptr;
        const bool wasNorth = mc.groupById(mgid)->mirrorPattern.neighbors & sketch::MirrorN;
        ck(tick && tick->isChecked() == wasNorth, "its North tick shows the definition");
        if (tick) tick->setChecked(!wasNorth);
        ck(bool(mc.groupById(mgid)->mirrorPattern.neighbors & sketch::MirrorN) != wasNorth,
           "and ticking it changes the mirror");

        // Back on a rectangular pattern the typed rows return.
        SketchCanvas rc;
        SketchPropertiesWidget rp;
        rp.setSketchCanvas(&rc);
        QGroupBox* rbox = patternBox(&rp);
        rc.setSketchContents({line}, {}, {});
        rc.selectEntity(1, false);
        ck(rc.createRectPattern(sketch::RectPatternDef{}), "a rectangular pattern");
        selectGroup(rc);
        // "Across runs" rather than "Count across": the library's own
        // rectangular list has a Count across row too, so only the typed
        // page's direction control tells the two pages apart.
        ck(rbox && shownRow(rbox, &rp, QStringLiteral("Across runs")),
           "a rectangular pattern still shows its typed rows");
    }

    // =================================================================
    //  Restore All and Explode are reachable: the panel and the menu
    // =================================================================
    std::printf("pattern: Restore All and Explode are reachable\n");
    {
        SketchCanvas wc;
        SketchPropertiesWidget wp;
        wp.setSketchCanvas(&wc);
        SketchEntity line(sketch::createLine(1, QPointF(0, 0), QPointF(10, 0)));
        wc.setSketchContents({line}, {}, {});
        wc.selectEntity(1, false);
        sketch::RectPatternDef def;
        def.countX = 3;
        def.distanceX = 25.0;
        ck(wc.createRectPattern(def), "a pattern for the whole-pattern actions");
        int gid = -1;
        for (const SketchGroup& g : wc.groups()) if (g.hasPattern) gid = g.id;
        const auto selectAll = [&]() {
            wc.clearSelection();
            if (const SketchGroup* g = wc.groupById(gid))
                for (int e : g->entityIds) wc.selectEntity(e, true);
        };
        selectAll();
        auto* restore = wp.findChild<QPushButton*>(QStringLiteral("patternRestoreAll"));
        auto* explode = wp.findChild<QPushButton*>(QStringLiteral("patternExplode"));
        ck(restore && explode && restore->isVisibleTo(&wp) && explode->isVisibleTo(&wp),
           "the Pattern section has Restore All and Explode buttons");
        ck(restore && !restore->isEnabled(), "Restore All is off while nothing is suppressed");

        int firstCopy = -1;
        for (const SketchEntity& e : wc.entities())
            if (e.patternSourceId >= 0 && e.patternIx == 1) firstCopy = e.id;
        ck(wc.setPatternInstanceSuppressed(firstCopy, true), "one copy is suppressed");
        selectAll();
        ck(restore && restore->isEnabled(), "and then Restore All is on");
        if (restore) restore->click();
        const SketchGroup* after = wc.groupById(gid);
        ck(after && after->patternSuppressed.empty(), "clicking it brings the copy back");

        // Explode asks first. No leaves the pattern alone; Yes explodes.
        const auto answer = [](QMessageBox::StandardButton which) {
            QTimer::singleShot(0, [which]() {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                    box->button(which)->click();
            });
        };
        selectAll();
        answer(QMessageBox::No);
        if (explode) explode->click();
        ck(wc.groupById(gid) != nullptr, "answering No to Explode leaves the pattern");
        selectAll();
        answer(QMessageBox::Yes);
        if (explode) explode->click();
        ck(wc.groupById(gid) == nullptr && instanceCount(wc) == 0,
           "answering Yes explodes it into ordinary geometry");
        wc.undo();
        ck(wc.groupById(gid) != nullptr, "and one undo brings the pattern back");

        // Right-clicking a copy offers both, in the menu that opens there.
        QStringList offered;
        QTimer::singleShot(0, [&offered]() {
            if (auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
                for (QAction* a : menu->actions()) offered << a->text();
                menu->close();
            }
        });
        wc.clearSelection();
        const QPointF at = wc.toScreen(QPointF(30.0, 0.0));   // the first copy
        QContextMenuEvent menuEvent(QContextMenuEvent::Mouse, at.toPoint(),
                                    wc.mapToGlobal(at.toPoint()));
        QCoreApplication::sendEvent(&wc, &menuEvent);
        ck(offered.contains(QStringLiteral("Restore All Instances"))
               && offered.contains(QStringLiteral("Explode Pattern...")),
           "the right-click menu on a copy offers Restore All and Explode");
    }

    if (fails == 0) std::printf("pattern_panel_smoke: ALL PASS\n");
    else            std::printf("pattern_panel_smoke: %d FAILURE(S)\n", fails);
    return fails ? 1 : 0;
}
