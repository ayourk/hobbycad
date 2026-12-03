// =====================================================================
//  src/libhobbycad/core.cpp — Library initialization
// =====================================================================
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include "hobbycad/core.h"
#include <hobbycad/sketch/solver.h>

#include "hobbycad_version_info.h"   // generated: cmake/HobbyCADVersion.cmake

// OCCT kernel headers
#include <Standard_Version.hxx>

#include <iostream>
#include <string>

namespace hobbycad {

const char* version()
{
    return HOBBYCAD_GEN_VERSION_FULL;
}

const char* displayVersion()
{
    return HOBBYCAD_GEN_VERSION_DISPLAY;
}

const char* nightlyStamp()
{
    return HOBBYCAD_GEN_NIGHTLY;
}

namespace {

/// CMake writes "unknown" where it found no commit.
const char* known(const char* value)
{
    return std::string(value) == "unknown" ? "" : value;
}

}  // namespace

const char* gitCommit()
{
    return known(HOBBYCAD_GEN_GIT_COMMIT);
}

const char* gitCommitDate()
{
    return gitCommit()[0] ? known(HOBBYCAD_GEN_GIT_DATE) : "";
}

bool gitModified()
{
    return HOBBYCAD_GEN_GIT_DIRTY != 0;
}

bool initialize()
{
    // A solver library from another build would misread every structure
    // handed to it. Refuse to start rather than solve with it.
    const std::string mismatch = sketch::solverLibraryMismatch();
    if (!mismatch.empty()) {
        std::cerr << "HobbyCAD: " << mismatch << ".\n";
        return false;
    }

    // Give the constraint solver somewhere to report a fatal condition.
    // Without this a fault inside libslvs ends the process with its
    // diagnostic written to a stderr the application never reads.
    sketch::installSolverFatalHandler();

    // Phase 0: no other library-wide state to set up yet.
    // Future phases will register OCCT XDE drivers, initialize
    // the plugin system, etc.
    return true;
}

void shutdown()
{
    // Phase 0: nothing to tear down.
}

bool hasConstraintSolver()
{
#ifdef HAVE_SLVS
    return true;
#else
    return false;
#endif
}

}  // namespace hobbycad
