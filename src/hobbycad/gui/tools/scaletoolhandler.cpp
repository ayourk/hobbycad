// =====================================================================
//  src/hobbycad/gui/tools/scaletoolhandler.cpp — scale by the scroll wheel
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  See scaletoolhandler.h for whose rules these are and why the wheel is
//  not a conflict.

#include "scaletoolhandler.h"

#include "../sketchcanvas.h"
#include "../sketchutils.h"   // toLibraryEntities

#include <hobbycad/sketch/queries.h>
#include <hobbycad/sketch/transform.h>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <cmath>

namespace hobbycad {

void ScaleToolHandler::reset()
{
    m_members.clear();
    m_factorX = 1.0;
    m_factorY = 1.0;
    m_active = false;
}

void ScaleToolHandler::begin(SketchCanvas& canvas)
{
    reset();
    m_members = canvas.selectedMemberIds();
    if (m_members.empty()) return;

    // The center everything scales about: the selection's own, matching
    // GroupTransformParams' default and the group pivot rule the pattern
    // work settled.
    m_center = sketch::memberCenter(hobbycad::toLibraryEntities(canvas.entities()), m_members);
    m_active = true;

    // The panel's Transform section still opens, so a person who wants an
    // exact factor can type one. The wheel does not replace that; it adds a
    // way to FEEL the result, which a number cannot give.
    canvas.transformSelectedEntities(TransformType::Scale);
}

void ScaleToolHandler::cancel(SketchCanvas& canvas)
{
    if (m_active && (m_factorX != 1.0 || m_factorY != 1.0)) canvas.update();
    reset();
}

QString ScaleToolHandler::hint(const SketchCanvas& canvas) const
{
    if (canvas.selectedEntityIds().isEmpty()) {
        return tr("Scale: select the geometry to scale first.");
    }
    if (m_factorX == 1.0 && m_factorY == 1.0) {
        return tr("Scale: roll the wheel to resize  (Shift = fine, Ctrl = width only, "
                  "Alt = height only).  Click or Enter to apply, Esc to cancel.");
    }
    // A wheel gives no absolute reference, so the figure has to be shown,
    // and once the two axes part company, both of them.
    if (m_factorX == m_factorY) {
        return tr("Scale: %1%  -  click or Enter to apply, Esc to cancel.")
            .arg(m_factorX * 100.0, 0, 'f', 1);
    }
    return tr("Scale: width %1%, height %2%  -  click or Enter to apply, Esc to cancel.")
        .arg(m_factorX * 100.0, 0, 'f', 1)
        .arg(m_factorY * 100.0, 0, 'f', 1);
}

sketch::GroupTransformParams ScaleToolHandler::paramsFor() const
{
    // One builder for the preview and the commit, so what is drawn and what is
    // applied cannot disagree about a factor.
    sketch::GroupTransformParams params;
    params.kind = sketch::GroupTransformKind::Scale;
    params.factor = m_factorX;
    // Equal factors leave factorY at zero, meaning uniform, so the common case
    // never touches the non-uniform code path at all.
    params.factorY = (m_factorX == m_factorY) ? 0.0 : m_factorY;
    params.center = m_center;
    params.centerGiven = true;
    return params;
}

bool ScaleToolHandler::wheel(SketchCanvas& canvas, QWheelEvent* event)
{
    if (!m_active) return false;   // decline, so the canvas falls through to zoom

    const double step = stepFactor(wheelFine(event->modifiers()));
    const WheelAxes axes = wheelAxesFor(event->modifiers());
    // wheelTurn reads a sideways notch too: some platforms turn Alt+wheel
    // into a horizontal scroll, and Alt is the height key.
    const int turn = wheelTurn(event);
    if (turn == 0) return true;
    const double by = (turn > 0) ? step : 1.0 / step;

    if (axes.x) m_factorX *= by;
    if (axes.y) m_factorY *= by;

    // A factor is a size, so it may not reach zero or turn negative; a
    // negative scale is a mirror, and asking for one by scrolling down far
    // enough would be a surprise rather than a choice.
    const auto clamp = [](double& f) {
        if (f < 1e-4) f = 1e-4;
        if (f > 1e4)  f = 1e4;
    };
    clamp(m_factorX);
    clamp(m_factorY);

    emit canvas.toolHintChanged(hint(canvas));
    canvas.update();
    return true;
}

bool ScaleToolHandler::keyPress(SketchCanvas& canvas, QKeyEvent* event)
{
    if (!m_active) return false;
    if (event->key() == Qt::Key_Escape) {
        // Nothing was committed along the way, so abandoning is just
        // forgetting the factor.
        reset();
        canvas.update();
        return true;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        return mousePress(canvas, nullptr, QPointF());
    }
    return false;
}

bool ScaleToolHandler::mousePress(SketchCanvas& canvas, QMouseEvent*, const QPointF&)
{
    if (!m_active) return false;
    if (m_factorX == 1.0 && m_factorY == 1.0) {
        // Nothing to apply, and pushing an identity transform onto the undo
        // stack would be a step that undoes nothing.
        return true;
    }

    sketch::GroupTransformParams params = paramsFor();
    // ONE undo for the whole gesture. A person who rolled twenty notches
    // wants one undo, not twenty, which is why nothing was committed until
    // now.
    const sketch::GroupTransformResult r = canvas.applyTransform(params);

    // An unequal stretch can be REFUSED: a Radius or an Angle inside the
    // selection would stop meaning anything. Say why, and keep the gesture so
    // the person can scale evenly instead without starting over.
    if (!r.refusal.empty()) {
        emit canvas.toolHintChanged(QString::fromStdString(r.refusal));
        return true;
    }
    // A circle stretched unequally is an ellipse now. That is a change of
    // TYPE, which is the sort of thing a person needs told.
    if (!r.convertedEntityIds.empty()) {
        emit canvas.toolHintChanged(
            tr("%n circle(s) or arc(s) became ellipses: an unequal stretch cannot keep "
               "them round.", "", static_cast<int>(r.convertedEntityIds.size())));
    }

    reset();
    m_active = !canvas.selectedMemberIds().empty();
    if (m_active) m_members = canvas.selectedMemberIds();
    canvas.update();
    return true;
}

bool ScaleToolHandler::drawPreview(SketchCanvas& canvas, QPainter& painter)
{
    if (!m_active || (m_factorX == 1.0 && m_factorY == 1.0)) return false;

    // The preview runs the SAME library call the commit will, onto scratch
    // copies. Never a cheaper approximation: two code paths for one result
    // eventually disagree, and then the preview lies about what the click
    // will do.
    std::vector<sketch::Entity> scratch = hobbycad::toLibraryEntities(canvas.entities());
    std::vector<sketch::Constraint> scratchC =
        hobbycad::toLibraryConstraints(canvas.constraints());

    const sketch::GroupTransformParams params = paramsFor();
    // The two ids are only used when a transform ADDS geometry (a copy, or
    // a pinned reference line for a repaired constraint). A scale preview
    // adds neither, and anything it did add is thrown away with the scratch.
    const sketch::GroupTransformResult r =
        sketch::transformEntities(scratch, scratchC, m_members, params, 1, 1);
    if (!r.refusal.empty()) return false;

    QPen pen(QColor(0, 150, 220));
    pen.setStyle(Qt::DashLine);
    pen.setWidth(1);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    for (const sketch::Entity& e : scratch) {
        if (!hobbycad::contains(m_members, e.id)) continue;
        const std::vector<Point2D> poly = sketch::tessellate(e, 0.05);
        for (std::size_t i = 0; i + 1 < poly.size(); ++i) {
            painter.drawLine(canvas.toScreen(QPointF(poly[i].x, poly[i].y)),
                             canvas.toScreen(QPointF(poly[i + 1].x, poly[i + 1].y)));
        }
    }

    // The center, so it is clear what the geometry is growing away from.
    const QPoint c = canvas.toScreen(QPointF(m_center.x, m_center.y));
    painter.drawLine(c.x() - 6, c.y(), c.x() + 6, c.y());
    painter.drawLine(c.x(), c.y() - 6, c.x(), c.y() + 6);
    return true;
}

}  // namespace hobbycad
