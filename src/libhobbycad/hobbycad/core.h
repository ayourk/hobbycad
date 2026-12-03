// =====================================================================
//  src/libhobbycad/hobbycad/core.h — Library initialization and export macros
// =====================================================================
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_CORE_H
#define HOBBYCAD_CORE_H

// ---- Export macro ----------------------------------------------------
//
// When building libhobbycad as a shared library, HOBBYCAD_SHARED and
// HOBBYCAD_BUILDING are defined.  Consumers linking against the shared
// library only see HOBBYCAD_SHARED (set as a PUBLIC compile definition).

#if defined(HOBBYCAD_SHARED)
  #if defined(HOBBYCAD_BUILDING)
    #if defined(_WIN32)
      #define HOBBYCAD_EXPORT __declspec(dllexport)
    #else
      #define HOBBYCAD_EXPORT __attribute__((visibility("default")))
    #endif
  #else
    #if defined(_WIN32)
      #define HOBBYCAD_EXPORT __declspec(dllimport)
    #else
      #define HOBBYCAD_EXPORT
    #endif
  #endif
#else
  #define HOBBYCAD_EXPORT
#endif

#include <string>

namespace hobbycad {

/// The version, for programs: "0.0.1", or for a nightly build the base
/// followed by its stamp, "0.0.1.2026.10.07" (cmake/HobbyCADVersion.cmake).
HOBBYCAD_EXPORT const char* version();

/// The version, for people: "0.0.1", or "Nightly 2026.10.07 (0.0.1)".
/// Written after the name: "HobbyCAD " + displayVersion().
HOBBYCAD_EXPORT const char* displayVersion();

/// A nightly build's stamp, "2026.10.07" or "2026.10.07.1"; empty for a
/// release build.
HOBBYCAD_EXPORT const char* nightlyStamp();

/// The git commit this build is from, the full hash; empty when the build
/// did not come from a git checkout (a source package, a tarball).
HOBBYCAD_EXPORT const char* gitCommit();

/// That commit's date, ISO 8601 ("2026-11-10T15:04:05-07:00"); empty when
/// the commit is unknown.
HOBBYCAD_EXPORT const char* gitCommitDate();

/// Whether tracked files differed from that commit when it was built.
HOBBYCAD_EXPORT bool gitModified();

/// Initialize the OCCT kernel and any other library-wide state.
/// Call once at application startup before using other functions.
/// Returns true on success, false (with the reason on stderr) when the
/// solver library loaded does not match the one HobbyCAD was built against
/// (sketch::solverLibraryMismatch()).
HOBBYCAD_EXPORT bool initialize();

/// Shut down the library and release resources.
/// Call once at application exit.
HOBBYCAD_EXPORT void shutdown();

// =====================================================================
//  Library Capabilities
// =====================================================================

/// Check if constraint solving is available.
/// Returns true if this library was built with libslvs support.
///
/// Downstream developers should use this to determine if parametric
/// constraint solving is available before using sketch::Solver.
///
/// Example:
/// @code
///     if (hobbycad::hasConstraintSolver()) {
///         // Enable constraint tools in UI
///         sketch::Solver solver;
///         solver.solve(entities, constraints);
///     } else {
///         // Disable constraint UI or show warning
///     }
/// @endcode
HOBBYCAD_EXPORT bool hasConstraintSolver();

}  // namespace hobbycad

#endif  // HOBBYCAD_CORE_H

