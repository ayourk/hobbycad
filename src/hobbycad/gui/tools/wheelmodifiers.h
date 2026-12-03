// =====================================================================
//  src/hobbycad/gui/tools/wheelmodifiers.h — what a wheel notch means
// =====================================================================
//
//  One place for the modifier scheme every wheel gesture shares, so the
//  Scale tool and a pattern's spacing cannot drift apart. Aaron, 2026-09-18:
//  "non-uniform X and Y scale can probably be done with some combination of
//  Ctrl, Shift, Alt. Same for spacing."
//
//    (none)        both axes, coarse
//    Shift         both axes, fine
//    Ctrl          X (width, or "across") only
//    Ctrl+Shift    X only, fine
//    Alt           Y (height, or "down") only
//    Alt+Shift     Y only, fine
//
//  Ctrl and Alt together mean both, the same as neither, so no combination
//  is a dead key. Alt was checked against this machine's window manager
//  before it was chosen: fluxbox binds window moves to Super and the wheel
//  only on the desktop and toolbar, so Alt+wheel reaches the canvas.
//
//  The one platform quirk lives here too, because both gestures need it: on
//  some platforms Alt turns a vertical wheel into a HORIZONTAL one, so a
//  notch arrives in angleDelta().x(). A copy of this that read only y would
//  make Alt silently do nothing there.
//
//  Kept in the GUI rather than the library because it maps Qt modifier keys,
//  which are front-end input; the arithmetic a notch drives is the library's
//  (sketch::patternSpacingStep, sketch::transformEntities).
//
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_WHEELMODIFIERS_H
#define HOBBYCAD_WHEELMODIFIERS_H

#include <QPoint>
#include <QWheelEvent>

namespace hobbycad {

/// Which axes one notch acts on.
struct WheelAxes {
    bool x = true;
    bool y = true;
};

/// The axes the held modifiers pick.
inline WheelAxes wheelAxesFor(Qt::KeyboardModifiers mods)
{
    const bool ctrl = (mods & Qt::ControlModifier) != 0;
    const bool alt = (mods & Qt::AltModifier) != 0;
    WheelAxes a;
    if (ctrl && !alt) a.y = false;
    else if (alt && !ctrl) a.x = false;
    return a;
}

/// True when Shift asks for the fine step.
inline bool wheelFine(Qt::KeyboardModifiers mods)
{
    return (mods & Qt::ShiftModifier) != 0;
}

/// Which way the wheel turned: +1, -1, or 0 for no turn at all. Reads the
/// horizontal delta when the vertical one is empty, for the Alt quirk above.
inline int wheelTurn(const QWheelEvent* event)
{
    const QPoint delta = event->angleDelta();
    const int turn = (delta.y() != 0) ? delta.y() : delta.x();
    return (turn > 0) ? 1 : (turn < 0 ? -1 : 0);
}

}  // namespace hobbycad
#endif
