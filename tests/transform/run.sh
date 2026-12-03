#!/bin/sh
# Group-transform tests: the rectangle acceptance matrix at library level.
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
LIB=$BUILD/src/libhobbycad/libhobbycad.a
[ -f "$LIB" ] || { echo "error: $LIB not found; build the project first" >&2; exit 2; }
. "$ROOT/tests/hc-flags.sh"   # HC_QT, hc_qt_*, HC_IMG_LIBS, HC_DEPS_*

QT_CFLAGS=$(hc_qt_cflags Qt6Gui)
QT_LIBS=$(hc_qt_libs Qt6Gui Qt6Core)
OCCT_CFLAGS=""
for d in /usr/include/opencascade /usr/local/include/opencascade; do [ -d "$d" ] && OCCT_CFLAGS="-I$d" && break; done
OUT=$(mktemp -d); trap 'rm -rf "$OUT"' EXIT
STATUS=0
# Every .cpp here is a test: a file added later runs without editing a list.
for src in "$ROOT/tests/transform"/*.cpp; do
    t=$(basename "$src" .cpp)
    printf '\n=== %s ===\n' "$t"
    g++ -std=c++17 -I"$ROOT/src/libhobbycad" $QT_CFLAGS $OCCT_CFLAGS $HC_DEPS_CFLAGS -fPIC \
        -o "$OUT/$t" "$ROOT/tests/transform/$t.cpp" "$LIB" $HC_DEPS_LIBS $HC_SLVS_LIBS $QT_LIBS $HC_IMG_LIBS || { STATUS=1; continue; }
    "$OUT/$t" || STATUS=1
done
if [ "$STATUS" -eq 0 ]; then echo "transform tests: ALL PASS"; else echo "transform tests: FAILURES"; fi
exit "$STATUS"
