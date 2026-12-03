// =====================================================================
//  src/hobbycad/gui/tools/scaletoolhandler.h — scale by the scroll wheel
// =====================================================================
//
//  Aaron, 2026-09-18, in his own steps:
//
//    1. Select the geometry you want to scale.
//    2. Select the scale tool from the toolbar.
//    3. Scroll wheel stops zoom and adjusts scale.
//
//  Step 3 sounds like it fights the one thing the wheel means in every CAD
//  program, and it does not. `SketchCanvas::wheelEvent` already opens with
//  "The active tool handles the wheel; if it declines, fall through to
//  zoom", and Slot and Polygon already claim it for half-width and side
//  count. So the wheel means scale ONLY while this tool is active and stays
//  zoom everywhere else: the existing protocol, not an exception to it,
//  and nothing to explain to anyone who never uses the tool.
//
//  What this adds is only the GESTURE. The capability was already there and
//  is not duplicated here:
//
//    * `sketch::transformEntities()` scales an arbitrary selection and
//      REPAIRS the constraints inside it: Distance, Radius and Diameter
//      values scale with the geometry while angles stay put, which is the
//      part a naive scale gets wrong.
//    * The command `sketch.transform.scale` and the command line's
//      `transform scale <f> [about <x>,<y>]` already drive it.
//
//  Its own file rather than another class in optoolhandlers.h, because that
//  file's own rule says a handler moves out "the moment it grows a preview,
//  a dimension field or a second stage". This has a preview and a second
//  stage.
//
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_SCALETOOLHANDLER_H
#define HOBBYCAD_SCALETOOLHANDLER_H

#include "sketchtoolhandler.h"
#include "wheelmodifiers.h"

#include <hobbycad/types.h>   // Point2D
#include <hobbycad/sketch/transform.h>   // GroupTransformParams

#include <QCoreApplication>

#include <vector>

namespace hobbycad {

class ScaleToolHandler : public SketchToolHandler {
    Q_DECLARE_TR_FUNCTIONS(hobbycad::SketchCanvas)
public:
    SketchTool tool() const override { return SketchTool::Scale; }
    bool initDimFields(SketchCanvas&) override { return true; }

    void begin(SketchCanvas& canvas) override;
    void cancel(SketchCanvas& canvas) override;
    QString hint(const SketchCanvas& canvas) const override;

    bool wheel(SketchCanvas& canvas, QWheelEvent* event) override;
    bool mousePress(SketchCanvas& canvas, QMouseEvent* event, const QPointF& world) override;
    bool keyPress(SketchCanvas& canvas, QKeyEvent* event) override;
    bool drawPreview(SketchCanvas& canvas, QPainter& painter) override;
    bool gestureInProgress(const SketchCanvas&) const override {
        return m_active && (m_factorX != 1.0 || m_factorY != 1.0);
    }

    /// One wheel notch, as a multiplier.
    ///
    /// MULTIPLICATIVE rather than additive, so scaling up and back down
    /// returns exactly where it started: the same shape as the zoom this
    /// replaces. An additive step does not: +0.1 five times then -0.1 five
    /// times leaves 1.0, but the intermediate sizes are not symmetric, and
    /// the factor can be driven to zero or negative.
    static double stepFactor(bool fine) { return fine ? 1.01 : 1.05; }

    /// Which axes a notch acts on, and whether it is fine, come from
    /// wheelmodifiers.h: one scheme shared with a pattern's spacing, so the
    /// two gestures cannot drift apart.

    /// The factors so far, for a caller that wants to show them.
    double factorX() const { return m_factorX; }
    double factorY() const { return m_factorY; }

private:
    void reset();
    sketch::GroupTransformParams paramsFor() const;

    std::vector<int> m_members;   ///< what was selected when the tool began
    Point2D m_center;             ///< the selection's geometric center
    /// The gesture so far, per axis. Equal is a uniform scale; different is
    /// a stretch, which the library converts or refuses as it must.
    double  m_factorX = 1.0;
    double  m_factorY = 1.0;
    bool    m_active = false;
};

}  // namespace hobbycad
#endif
