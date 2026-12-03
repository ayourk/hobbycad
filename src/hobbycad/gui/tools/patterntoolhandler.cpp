// =====================================================================
//  src/hobbycad/gui/tools/patterntoolhandler.cpp — the Pattern tool
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  See patterntoolhandler.h for the two jobs this tool does.

#include "patterntoolhandler.h"
#include "wheelmodifiers.h"

#include "../sketchcanvas.h"

#include <hobbycad/sketch/pattern.h>
#include <hobbycad/sketch/properties.h>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>

#include <cmath>

namespace hobbycad {

namespace {

/// The pattern a spacing gesture would act on: the selection, when it is one
/// whole rectangular or path pattern. Circular and mirror patterns have no
/// spacing to change (a circle has a count and a sweep, a mirror a cell)
/// so for them the wheel stays zoom.
const sketch::Group* spacingTarget(const SketchCanvas& canvas)
{
    const int gid = canvas.selectedWholeGroupId();
    if (gid < 0) return nullptr;
    const sketch::Group* g = canvas.groupById(gid);
    if (!g || !g->hasPattern) return nullptr;
    if (g->patternKind != sketch::PatternKind::Rectangular
        && g->patternKind != sketch::PatternKind::Path) {
        return nullptr;
    }
    return g;
}

}  // namespace

bool PatternHandler::applyCreationMode(SketchCanvas& canvas, int modeValue)
{
    m_mode = static_cast<CreationMode>(modeValue);
    m_collecting = false;
    // The variant is known only here: choosing it activates the tool first
    // and sets the mode after, so `begin` would still see the last variant.
    // Geometry selected beforehand is what the pattern is made of.
    if (canvas.selectionIsPatternable()) {
        // Mirror, Path and Radial Mirror take a second step (an axis, a
        // guide, a center or arc), so the selection waits for it; the others
        // are made at once.
        if (waitsForSecondStep()) {
            m_collecting = true;
            emit canvas.toolHintChanged(hint(canvas));
        } else {
            createFromSelection(canvas);
        }
    } else {
        emit canvas.toolHintChanged(hint(canvas));
    }
    return true;
}

bool PatternHandler::waitsForSecondStep() const
{
    return m_mode == CreationMode::PatternMirror || !createsFromSelectionAlone();
}

bool PatternHandler::createsFromSelectionAlone() const
{
    return m_mode != CreationMode::PatternPath && m_mode != CreationMode::PatternRadialMirror;
}

void PatternHandler::createFromSelection(SketchCanvas& canvas)
{
    m_collecting = false;
    switch (m_mode) {
    case CreationMode::PatternPath:
    case CreationMode::PatternRadialMirror:
        // A second input is needed; the hint asks for it and the next click
        // supplies it.
        emit canvas.toolHintChanged(hint(canvas));
        return;
    case CreationMode::PatternMirror:
        canvas.createMirrorPattern(sketch::MirrorPatternDef{});
        return;
    case CreationMode::PatternCircular:
    case CreationMode::PatternArc:
        // A circular pattern owns a real construction guide, so it appears
        // with one at a workable radius and count, then is tuned in the
        // panel, where the radius drives the drawn circle.
        canvas.createCircPattern(sketch::CircPatternDef{},
                                 m_mode == CreationMode::PatternArc);
        return;
    default:
        // A rectangular pattern has no guide to draw, so it appears at once
        // with workable defaults -- spaced by the selection's own extent, so
        // it never lands on top of itself -- and is adjusted in the panel or
        // on the wheel: the same "the pattern reveals itself, then you tune
        // it" flow the circular kinds get.
        canvas.createRectPattern(canvas.defaultRectPattern());
        return;
    }
}

QString PatternHandler::hint(const SketchCanvas& canvas) const
{
    // Mid-gesture, the figures: a wheel gives no absolute reference.
    if (m_spacingGroup >= 0) {
        if (m_current.patternKind == sketch::PatternKind::Path) {
            return tr("Pattern spacing: %1 along the path  -  click or Enter to apply, "
                      "Esc to cancel.")
                .arg(m_current.pathPattern.spacing, 0, 'f', 3);
        }
        return tr("Pattern spacing: across %1, down %2  -  click or Enter to apply, "
                  "Esc to cancel.")
            .arg(m_current.pattern.distanceX, 0, 'f', 3)
            .arg(m_current.pattern.distanceY, 0, 'f', 3);
    }

    // Geometry collected, waiting for the step that makes the pattern.
    if (m_collecting && createsFromSelectionAlone() && canvas.selectionIsPatternable()) {
        if (m_mode == CreationMode::PatternMirror) {
            return tr("Mirror: click a line to mirror across it, or press Enter or click "
                      "empty space for a fitted axis  (Ctrl = add more)");
        }
        return tr("Pattern: press Enter, or click empty space, to make it from the "
                  "selection  (Ctrl = add more)");
    }

    // A pattern already selected: say what the wheel will do before it is
    // turned, since nothing else on screen does.
    if (const sketch::Group* g = spacingTarget(canvas)) {
        if (g->patternKind == sketch::PatternKind::Path) {
            return tr("Pattern spacing: roll the wheel to space instances along the path  "
                      "(Shift = finer steps).");
        }
        return g->pattern.linkSpacing
                   ? tr("Pattern spacing: roll the wheel to change the spacing. The two "
                        "spacings are linked, so either key moves both  (Shift = finer "
                        "steps).")
                   : tr("Pattern spacing: roll the wheel to change the spacing  (Ctrl = "
                        "across only, Alt = down only, Shift = finer steps).");
    }

    switch (m_mode) {
    case CreationMode::PatternCircular:
        return tr("Circular pattern: select entities to repeat  (Ctrl = add)");
    case CreationMode::PatternArc:
        return tr("Arc pattern: select entities to repeat  (Ctrl = add)");
    case CreationMode::PatternMirror:
        return tr("Mirror: select entities to reflect  (Ctrl = add)");
    case CreationMode::PatternRadialMirror:
        // Two stages, like the path pattern: nothing about the geometry says
        // where a radial mirror is centered, so the person clicks it.
        return !canvas.selectionIsPatternable()
                   ? tr("Radial mirror: select entities to reflect  (Ctrl = add)")
                   : tr("Radial mirror: now click an arc to mirror across, or a point or "
                        "empty space for the center, outside the geometry  (Ctrl = add more "
                        "geometry)");
    case CreationMode::PatternPath:
        // Two stages, because this is the one variant whose guide is picked
        // rather than drawn or defaulted.
        return !canvas.selectionIsPatternable()
                   ? tr("Path pattern: select entities to repeat  (Ctrl = add)")
                   : tr("Path pattern: now click the construction path to follow. "
                        "Where you click is where the group sits.");
    default:
        return tr("Rectangular pattern: select entities to repeat  (Ctrl = add)");
    }
}

void PatternHandler::disarm()
{
    m_spacingGroup = -1;
    m_changed = false;
}

bool PatternHandler::armSpacing(SketchCanvas& canvas)
{
    const sketch::Group* g = spacingTarget(canvas);
    if (!g) return false;
    m_spacingGroup = g->id;
    m_original = *g;
    m_current = *g;
    if (g->patternKind == sketch::PatternKind::Path) {
        m_startX = g->pathPattern.spacing;
        m_startY = 0.0;
    } else {
        m_startX = g->pattern.distanceX;
        m_startY = g->pattern.distanceY;
    }
    m_changed = false;
    return true;
}

void PatternHandler::commitSpacing(SketchCanvas& canvas)
{
    if (m_spacingGroup >= 0 && m_changed) {
        canvas.commitPatternDefinition(m_spacingGroup, m_original, m_current);
    }
    disarm();
    emit canvas.toolHintChanged(hint(canvas));
}

void PatternHandler::abandonSpacing(SketchCanvas& canvas)
{
    // Nothing was recorded along the way, so abandoning is putting the
    // definition back and letting the instances follow it.
    if (m_spacingGroup >= 0 && m_changed) {
        canvas.previewPatternDefinition(m_spacingGroup, m_original);
    }
    disarm();
    emit canvas.toolHintChanged(hint(canvas));
}

void PatternHandler::cancel(SketchCanvas& canvas)
{
    m_collecting = false;
    abandonSpacing(canvas);
}

bool PatternHandler::wheel(SketchCanvas& canvas, QWheelEvent* event)
{
    // Armed lazily, so it does not matter whether the pattern was selected
    // before the tool was picked or after.
    if (m_spacingGroup < 0 && !armSpacing(canvas)) return false;   // back to zoom

    const int turn = wheelTurn(event);
    if (turn == 0) return true;
    const bool fine = wheelFine(event->modifiers());
    const WheelAxes axes = wheelAxesFor(event->modifiers());

    sketch::Group next = m_current;
    sketch::PropertyEdit edit;
    if (next.patternKind == sketch::PatternKind::Path) {
        // One spacing, so the axis keys have nothing to choose between.
        const double step = sketch::patternSpacingStep(m_startX, fine) * turn;
        edit = sketch::setPathPatternNumber(next.pathPattern, "spacing",
                                            next.pathPattern.spacing + step);
        // A path spacing of exactly zero would stack every instance in one
        // place and is refused. Stepping OVER it keeps the wheel moving
        // instead of sticking there; a negative spacing is legal and runs
        // the walk the other way.
        if (edit.problem != sketch::PropertyProblem::None) {
            edit = sketch::setPathPatternNumber(next.pathPattern, "spacing",
                                                next.pathPattern.spacing + 2.0 * step);
        }
    } else {
        edit = sketch::stepPatternSpacing(next.pattern, axes.x, axes.y,
                                          sketch::patternSpacingStep(m_startX, fine) * turn,
                                          sketch::patternSpacingStep(m_startY, fine) * turn);
    }
    if (edit.problem != sketch::PropertyProblem::None) return true;

    // The regeneration IS the preview, so what is drawn is what a click will
    // apply. A refusal (an extent axis left with one instance) keeps the
    // last good state rather than showing a pattern that cannot exist.
    if (!canvas.previewPatternDefinition(m_spacingGroup, next)) return true;
    m_current = next;
    m_changed = true;
    emit canvas.toolHintChanged(hint(canvas));
    return true;
}

bool PatternHandler::keyPress(SketchCanvas& canvas, QKeyEvent* event)
{
    if (m_collecting && m_spacingGroup < 0) {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            if (canvas.selectionIsPatternable()) createFromSelection(canvas);
            return true;
        }
        // Escape stops collecting and then does what Escape always does.
        if (event->key() == Qt::Key_Escape) m_collecting = false;
        return false;
    }
    if (m_spacingGroup < 0) return false;
    if (event->key() == Qt::Key_Escape) {
        abandonSpacing(canvas);
        return true;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        commitSpacing(canvas);
        return true;
    }
    return false;
}

bool PatternHandler::mousePress(SketchCanvas& canvas, QMouseEvent* event, const QPointF& worldPos)
{
    // A click finishes a spacing gesture, as Enter does, and does nothing
    // else: it must not also make a new pattern out of the one just adjusted.
    if (m_spacingGroup >= 0) {
        const bool changed = m_changed;
        commitSpacing(canvas);
        if (changed) return true;
    }

    const bool ctrlHeld = event && (event->modifiers() & Qt::ControlModifier) != 0;
    const int hitId = canvas.pick(worldPos);
    const bool haveSources = canvas.selectionIsPatternable();

    // A radial mirror's second stage: with geometry selected, a plain click
    // anywhere but on that geometry makes it. An arc adopts that arc, a
    // point the point (or the arc it sits on), anywhere else the snapped
    // position as the center.
    if (m_mode == CreationMode::PatternRadialMirror && haveSources && !ctrlHeld
        && !canvas.selectedEntityIds().contains(hitId)) {
        const QPointF at = canvas.snapToGeometry(worldPos);
        canvas.createRadialMirrorFromClick(hitId, Point2D(at.x(), at.y()));
        m_collecting = false;
        return true;
    }

    // A mirror's second step: a plain click on a line adopts it as the axis.
    // Anything else is taken as selection below.
    if (m_mode == CreationMode::PatternMirror && haveSources && hitId >= 0 && !ctrlHeld
        && canvas.createMirrorPatternOnLine(hitId)) {
        m_collecting = false;
        return true;
    }

    // A path pattern's second stage: one click names the guide AND says
    // where on it the group sits. Holding Ctrl keeps adding sources, so the
    // second stage begins when a plain click lands on something that is not
    // already a source.
    if (m_mode == CreationMode::PatternPath && haveSources && hitId >= 0 && !ctrlHeld
        && !canvas.selectedEntityIds().contains(hitId)) {
        canvas.createPathPattern(hitId, Point2D(worldPos.x(), worldPos.y()));
        m_collecting = false;
        return true;
    }

    if (hitId < 0) {
        // Empty space finishes a selection built inside the tool, for the
        // variants that need nothing more.
        if (m_collecting && haveSources && createsFromSelectionAlone())
            createFromSelection(canvas);
        return true;
    }

    // Anything else collects: a click never creates on its own, so several
    // entities can be gathered before the pattern is made.
    canvas.selectEntity(hitId, ctrlHeld);
    canvas.update();
    m_collecting = canvas.selectionIsPatternable();
    emit canvas.toolHintChanged(hint(canvas));
    return true;
}

}  // namespace hobbycad
