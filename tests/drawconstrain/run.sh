#!/bin/sh
# Draw-then-constrain: hint derivation, and which constraint a snap implies.
#
# hints.cpp needs Qt only: the code under test is one pure QString
# function. snapmap.cpp tests library code and links libhobbycad like the
# other suites do.
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
HERE=$(dirname "$0")

. "$ROOT/tests/hc-flags.sh"   # HC_QT, hc_qt_*, HC_IMG_LIBS, HC_DEPS_*

# Two halves, two rules. hints.cpp links no library, so it uses this
# machine's Qt and stays meaningful even against a Qt-free build of the
# library. snapmap.cpp links libhobbycad, so its flags follow the build.
QTM_CFLAGS=$(hc_machine_qt_cflags Qt6Widgets Qt6Gui Qt6Core)
QTM_LIBS=$(hc_machine_qt_libs Qt6Core)
QT_CFLAGS=$(hc_qt_cflags Qt6Widgets Qt6Gui Qt6Core)
QT_LIBS=$(hc_qt_libs Qt6Core)
if [ -z "$QTM_CFLAGS" ]; then
    # A suite that does not run cannot fail, so it must not pass.
    echo "  [FAIL] drawconstrain: cannot run, Qt6 development files not found"
    exit 1
fi

OUT=$(mktemp -d); trap 'rm -rf "$OUT"' EXIT
STATUS=0

# --- hint derivation (no library needed) ---
# shellcheck disable=SC2086
g++ -std=c++17 -fPIC \
    -I"$ROOT/src/hobbycad/gui" -I"$ROOT/src/hobbycad" -I"$ROOT/src/libhobbycad" \
    -I/usr/include/opencascade $QTM_CFLAGS \
    "$HERE/hints.cpp" "$ROOT/src/hobbycad/gui/tools/drawconstrainhandlers.cpp" \
    $QTM_LIBS -o "$OUT/hints" || STATUS=1
[ "$STATUS" -eq 0 ] && { "$OUT/hints" || STATUS=1; }

# --- snap -> constraint mapping (library) ---
LIB=$BUILD/src/libhobbycad/libhobbycad.a
if [ -f "$LIB" ]; then
    OCC_LIBS=$(ls /usr/lib/*/libTK*.so 2>/dev/null | sed 's|.*/lib\(TK[^.]*\)\.so|-l\1|' | tr '\n' ' ')
    # libslvs too: the library's solver is reached from the sketch code the
    # mapping touches.
    # shellcheck disable=SC2086
    g++ -std=c++17 -I"$ROOT/src/libhobbycad" -I/usr/include/opencascade $QT_CFLAGS $HC_DEPS_CFLAGS \
        "$HERE/snapmap.cpp" "$LIB" $HC_DEPS_LIBS $HC_SLVS_LIBS $QT_LIBS $HC_IMG_LIBS $OCC_LIBS -o "$OUT/snapmap" || STATUS=1
    [ -x "$OUT/snapmap" ] && { "$OUT/snapmap" || STATUS=1; }
else
    echo "  [FAIL] snapmap: cannot run, $LIB not found; build the project first"
    STATUS=1
fi

if [ "$STATUS" -eq 0 ]; then echo "drawconstrain tests: ALL PASS"; else echo "drawconstrain tests: FAILURES"; fi
exit "$STATUS"
