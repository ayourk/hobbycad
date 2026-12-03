// =====================================================================
//  src/hobbycad/softwaregl.h — software OpenGL that must load early (Windows)
//  Repository: ayourk/hobbycad
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//
//  On Linux and macOS the software renderer is part of the system's
//  OpenGL (Mesa's llvmpipe, Apple's Software Renderer): allowing it only
//  changes how OCCT asks for a context, which can happen at any time.
//
//  On Windows it is a different OpenGL library, Mesa's, shipped in
//  bin\mesa (packaging/windows/mesa/README.txt). GDI's pixel-format calls
//  go to whichever opengl32.dll the process loaded first, so Mesa has to
//  be the first: preloadIfAllowed() loads it by full path before Qt or
//  OCCT touches OpenGL, which hobbycad.exe permits by delay-loading
//  opengl32.dll. A process that started without it keeps Windows' own
//  OpenGL until it is started again.
//
// =====================================================================

#ifndef HOBBYCAD_SOFTWAREGL_H
#define HOBBYCAD_SOFTWAREGL_H

namespace hobbycad {
namespace softwaregl {

/// Windows: load Mesa from bin\mesa when the AllowSoftwareGL preference or
/// HOBBYCAD_GL_SOFTWARE=1 allows it. Call before the QApplication exists.
/// True when Mesa is now this process's OpenGL. Elsewhere: false, no-op.
bool preloadIfAllowed();

/// True when the AllowSoftwareGL preference or HOBBYCAD_GL_SOFTWARE=1
/// allows the viewport to run on a software renderer. Needs the
/// QApplication (preloadIfAllowed() reads the preference without one).
bool allowed();

/// True when preloadIfAllowed() loaded Mesa in this process (Windows).
bool loaded();

/// True when software OpenGL can be offered at all: always on Linux and
/// macOS; on Windows, when this installation has Mesa in bin\mesa.
bool available();

/// True when allowing software OpenGL takes effect without starting again:
/// everywhere but on Windows before Mesa is loaded.
bool switchesLive();

}  // namespace softwaregl
}  // namespace hobbycad

#endif  // HOBBYCAD_SOFTWAREGL_H
