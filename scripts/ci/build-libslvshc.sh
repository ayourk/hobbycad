#!/usr/bin/env bash
# =====================================================================
#  scripts/ci/build-libslvshc.sh — pinned libslvshc (HobbyCAD's solver fork)
#  SPDX-License-Identifier: GPL-3.0-only
#  Part of HobbyCAD (ayourk/hobbycad)
# =====================================================================
#
#  Usage: scripts/ci/build-libslvshc.sh [--static | --shared] [--prefix DIR]
#                                       [--workdir DIR]
#
#  Builds libslvshc from the release tarball of the HobbyCAD fork of
#  SolveSpace, the same file the PPA's slvshc builds from. --static (the
#  default) is for packages on distributions that ship no libslvshc: a
#  dependency on libslvshc.so.1 could not be satisfied there, so the solver
#  is linked in. Defaults: --prefix /usr/local, --workdir $TMPDIR/libslvshc.
#  Needs cmake, ninja and a C++17 compiler; the tarball carries every
#  submodule, Eigen included (a system Eigen 3 is preferred when found).
# =====================================================================
. "$(dirname "$0")/lib.sh"
LINK=static
PREFIX=/usr/local
WORK="${TMPDIR:-/tmp}/libslvshc"
while [ $# -gt 0 ]; do
    case $1 in
        --static) LINK=static ;;
        --shared) LINK=shared ;;
        --prefix) PREFIX=$2; shift ;;
        --workdir) WORK=$2; shift ;;
        *) die "unknown option $1 (see the header of $0)" ;;
    esac
    shift
done
require cmake ninja
fetch_source libslvshc "$WORK"
cd "$WORK"

OPTS=()
if [ "$LINK" = static ]; then
    # The temporary heap is C++17's monotonic buffer and mimalloc is not
    # built, so the archive needs nothing beyond the library itself.
    sed -i 's/add_library(slvs SHARED)/add_library(slvs STATIC)\ntarget_compile_definitions(slvs PUBLIC STATIC_LIB)/' src/slvs/CMakeLists.txt
    grep -q 'add_library(slvs STATIC)' src/slvs/CMakeLists.txt || die "the static-library edit did not apply to src/slvs/CMakeLists.txt"
fi
# Eigen's NEON isfinite_impl miscompiles on aarch64.
if [ "$(uname -m)" = aarch64 ]; then
    OPTS+=(-DCMAKE_CXX_FLAGS=-DEIGEN_DONT_VECTORIZE)
fi

cmake -B build -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    "${OPTS[@]}" \
    -DENABLE_GUI=OFF \
    -DENABLE_CLI=OFF \
    -DENABLE_OPENMP=OFF \
    -DENABLE_TESTS=OFF
cmake --build build --target slvs
install_into "$PREFIX" cmake --install build --component slvs
# A shared library in /usr/local is not in the loader cache until ldconfig
# runs, and the package builds run their test suites against it.
if [ "$LINK" = shared ] && [ "$(uname -s)" = Linux ] && command -v ldconfig >/dev/null 2>&1; then
    as_root ldconfig
fi
log "libslvshc $(pin libslvshc VERSION) ($LINK) installed in $PREFIX"
