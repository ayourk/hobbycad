// =====================================================================
//  src/hobbycad/gui/tools/patterntoolhandler.h — the Pattern tool
// =====================================================================
//
//  Two jobs, one tool:
//
//  CREATING a pattern: select the geometry first, then choose the variant
//  (Aaron, 2026-09-21: the user preselects "only the geometry to be
//  mirrored", the rule set for every kind). Rectangle, Circle and Arc are
//  made at once from a preselection. With nothing selected, clicks COLLECT
//  the geometry (Ctrl adds): a click never creates on its own, or a
//  multi-entity selection could not be built inside the tool.
//
//  Mirror, Path and Radial Mirror take a second step, which a preselection
//  waits for. Mirror: a click on an existing line adopts it as the axis, or
//  Enter (or empty space) fits one. Path: a click on the guide. Radial
//  Mirror: a click on an arc adopts it as an edge, on a point or empty space
//  sets the center. Adopted geometry is referenced, not owned.
//
//  A selection that is already part of a pattern starts nothing: there is no
//  pattern of a pattern, and a selected pattern is what the spacing wheel
//  below acts on.
//
//  ADJUSTING one: with a rectangular or path pattern selected, the scroll
//  wheel changes its spacing (Aaron, 2026-09-18: "Same for spacing", meaning
//  the Scale tool's Ctrl/Alt/Shift scheme). The wheel stays zoom for every
//  other selection, by the canvas's existing rule that a tool which declines
//  the wheel hands it back.
//
//  Moved out of optoolhandlers.h for the reason that file gives: a handler
//  leaves it "the moment it grows a preview, a dimension field or a second
//  stage". The spacing gesture is a preview with a second stage.
//
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_PATTERNTOOLHANDLER_H
#define HOBBYCAD_PATTERNTOOLHANDLER_H

#include "sketchtoolhandler.h"

#include <hobbycad/sketch/group.h>

#include <QCoreApplication>

namespace hobbycad {

class PatternHandler : public SketchToolHandler {
    Q_DECLARE_TR_FUNCTIONS(hobbycad::SketchCanvas)
public:
    SketchTool tool() const override { return SketchTool::Pattern; }
    bool initDimFields(SketchCanvas&) override { return true; }   // none
    bool applyCreationMode(SketchCanvas&, int modeValue) override;
    QString hint(const SketchCanvas& canvas) const override;
    void cancel(SketchCanvas& canvas) override;
    bool mousePress(SketchCanvas& canvas, QMouseEvent* event, const QPointF& world) override;
    bool keyPress(SketchCanvas& canvas, QKeyEvent* event) override;
    bool wheel(SketchCanvas& canvas, QWheelEvent* event) override;
    bool gestureInProgress(const SketchCanvas&) const override {
        return (m_spacingGroup >= 0 && m_changed) || m_collecting;
    }

    /// True while a spacing gesture is under way, for a caller that wants to
    /// know whether a click will apply one.
    bool adjustingSpacing() const { return m_spacingGroup >= 0; }

private:
    /// Start a spacing gesture on the selected pattern, if the selection is
    /// one whole rectangular or path pattern. False otherwise, which hands
    /// the wheel back to zoom.
    bool armSpacing(SketchCanvas& canvas);

    /// Finish it: apply as ONE undo step, however many notches it took.
    void commitSpacing(SketchCanvas& canvas);

    /// Abandon it: put the pattern back exactly as the gesture found it.
    void abandonSpacing(SketchCanvas& canvas);

    void disarm();

    /// Make the pattern the current variant calls for from the selection.
    /// For Path and Radial Mirror, which need a second input, it only asks
    /// for that input.
    void createFromSelection(SketchCanvas& canvas);

    /// True for the variants Enter (or a click on empty space) makes from
    /// the selection: all but Path and Radial Mirror, which need a pick.
    bool createsFromSelectionAlone() const;

    /// True for the variants a preselection does not make at once, because a
    /// second step can still choose something: Mirror's axis line, Path's
    /// guide, Radial Mirror's arc or center.
    bool waitsForSecondStep() const;

    CreationMode m_mode = CreationMode::PatternMirror;   // the first variant

    int          m_spacingGroup = -1;   ///< the pattern being adjusted, or -1
    sketch::Group m_original;           ///< as the gesture found it
    sketch::Group m_current;            ///< as the notches have left it
    /// The spacings the gesture started from. Each notch is a fixed share of
    /// these, so the same number of notches down returns exactly to the
    /// start. See sketch::patternSpacingStep for why it is additive.
    double m_startX = 0.0;
    double m_startY = 0.0;
    bool   m_changed = false;

    /// Geometry is being collected by clicks inside the tool, so Enter (or a
    /// click on empty space) will make the pattern.
    bool   m_collecting = false;
};

}  // namespace hobbycad
#endif
