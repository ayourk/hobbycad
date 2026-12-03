#!/bin/sh
# =====================================================================
#  tests/solver/run.sh — build and run the solver tests
#  SPDX-License-Identifier: GPL-3.0-only
# =====================================================================
#
#  Deliberately dependency-free: no gtest, no Catch2, no CMake target.
#  The project has not chosen a test framework yet (see ../README.txt), and
#  these tests are worth having NOW rather than after that decision. They
#  link the already-built static library, so build the project first.
#
#  Usage:  tests/solver/run.sh [path/to/build]
#
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
LIB=$BUILD/src/libhobbycad/libhobbycad.a

if [ ! -f "$LIB" ]; then
    echo "error: $LIB not found; build the project first" >&2
    exit 2
fi

. "$ROOT/tests/hc-flags.sh"   # HC_QT, hc_qt_*, HC_IMG_LIBS, HC_DEPS_*

QT_CFLAGS=$(hc_qt_cflags Qt6Gui)
# project.h includes OCCT headers, so anything touching the project model
# needs them on the include path even though these tests link none of it.
OCCT_CFLAGS=""
for d in /usr/include/opencascade /usr/local/include/opencascade; do
    [ -d "$d" ] && OCCT_CFLAGS="-I$d" && break
done
QT_LIBS=$(hc_qt_libs Qt6Gui Qt6Core)
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

STATUS=0
# Every .cpp here is a test: a file added later runs without editing a list.
for src in "$ROOT/tests/solver"/*.cpp; do
    t=$(basename "$src" .cpp)
    printf '\n=== %s ===\n' "$t"

    # Only a test that touches the PROJECT model needs OCCT at link time:
    # project.cpp lives in the same static library as brep_io.cpp, so pulling
    # it in drags OCCT symbols with it. Keyed off the include so the rule is
    # visible in the test source rather than hidden in a list here.
    EXTRA=""
    if grep -q "hobbycad/project.h" "$ROOT/tests/solver/$t.cpp"; then
        for l in TKernel TKMath TKBRep TKG2d TKG3d TKGeomBase TKTopAlgo \
                 TKPrim TKBO TKShHealing TKMesh TKService TKV3d TKDE \
                 TKXSBase TKDESTEP TKDESTL TKLCAF TKCAF TKCDF TKDECascade; do
            [ -n "$(ls /usr/lib/*/lib$l.so* 2>/dev/null | head -1)" ] && EXTRA="$EXTRA -l$l"
        done
    fi

    g++ -std=c++17 -I"$ROOT/src/libhobbycad" $QT_CFLAGS $OCCT_CFLAGS $HC_SLVS_CFLAGS $HC_DEPS_CFLAGS -fPIC \
        -o "$OUT/$t" "$ROOT/tests/solver/$t.cpp" "$LIB" $HC_DEPS_LIBS $HC_SLVS_LIBS $EXTRA $QT_LIBS $HC_IMG_LIBS \
        || { echo "  [FAIL] $t did not compile"; STATUS=1; continue; }
    "$OUT/$t" || STATUS=1
done

printf '\n'
[ $STATUS -eq 0 ] && echo "solver tests: ALL PASS" || echo "solver tests: FAILURES"
exit $STATUS
