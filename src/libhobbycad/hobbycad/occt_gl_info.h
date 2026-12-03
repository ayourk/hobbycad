// =====================================================================
//  occt_gl_info.h — what OpenGL an OCCT graphic driver is drawing with
//  SPDX-License-Identifier: GPL-3.0-only
//  Part of HobbyCAD (ayourk/hobbycad)
// =====================================================================
//
//  Kept apart from opengl_info.h, which needs no OCCT headers: only code
//  that already holds an OCCT driver has a reason to include this.
// =====================================================================
#pragma once

#include "core.h"
#include "opengl_info.h"

#include <Standard_Handle.hxx>

class Graphic3d_GraphicDriver;

namespace hobbycad {

/// Fill whichever of `info`'s renderer, vendor and version are still empty
/// from the OpenGL context `driver` (an OpenGl_GraphicDriver) has made.
/// probeOcctViewer() calls it, but on Windows OCCT makes no context until a
/// view is given a window (V3d_View::SetWindow), so a viewport calls it
/// again then: only that context names the renderer actually drawing,
/// Windows' GDI Generic included. Leaves `info` as it was when there is no
/// context yet. Never throws.
HOBBYCAD_EXPORT void fillGlInfoFromDriver(const opencascade::handle<Graphic3d_GraphicDriver>& driver,
                                          OpenGLInfo& info);

}  // namespace hobbycad
