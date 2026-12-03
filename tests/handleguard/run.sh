#!/bin/sh
# A handle drag must not be able to collapse an edge to zero length.
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
HERE=$(dirname "$0")
. "$ROOT/tests/hc-flags.sh"   # HC_QT, hc_qt_*, HC_IMG_LIBS, HC_DEPS_*

QT_CFLAGS=$(hc_qt_cflags Qt6Gui Qt6Core)
QT_LIBS=$(hc_qt_libs Qt6Gui Qt6Core)
# minedge.cpp includes no Qt header: it needs Qt only to match a library
# that was built with it. A Qt-free build is a valid thing to test here, so
# demand Qt only when the build itself has Qt.
if [ "$HC_QT" = 1 ] && [ -z "$QT_CFLAGS$HC_DEPS_CFLAGS" ]; then
    echo "  [FAIL] handleguard: cannot run, Qt6 development files not found"; exit 1
fi
LIB=$BUILD/src/libhobbycad/libhobbycad.a
if [ ! -f "$LIB" ]; then
    echo "  [FAIL] handleguard: cannot run, $LIB not found; build the project first"; exit 1
fi
OUT=$(mktemp -d); trap 'rm -rf "$OUT"' EXIT
STATUS=0
OCC_LIBS=$(ls /usr/lib/*/libTK*.so 2>/dev/null | sed 's|.*/lib\(TK[^.]*\)\.so|-l\1|' | tr '\n' ' ')
# shellcheck disable=SC2086
g++ -std=c++17 -I"$ROOT/src/libhobbycad" -I/usr/include/opencascade $QT_CFLAGS $HC_DEPS_CFLAGS -fPIC \
    -o "$OUT/minedge" "$HERE/minedge.cpp" "$LIB" $HC_DEPS_LIBS $HC_SLVS_LIBS $OCC_LIBS $QT_LIBS $HC_IMG_LIBS || STATUS=1
[ "$STATUS" -eq 0 ] && { "$OUT/minedge" || STATUS=1; }
if [ "$STATUS" -eq 0 ]; then echo "handleguard tests: ALL PASS"; else echo "handleguard tests: FAILURES"; fi
exit "$STATUS"
