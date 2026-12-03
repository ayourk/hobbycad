#!/bin/sh
# =====================================================================
#  tests/project/run.sh — project file format tests
#  SPDX-License-Identifier: GPL-3.0-only
# =====================================================================
#  Dependency-free, same approach as tests/solver/run.sh: link the built
#  static library directly, no test framework. Build the project first.
#
#  Usage:  tests/project/run.sh [path/to/build]
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
LIB=$BUILD/src/libhobbycad/libhobbycad.a
[ -f "$LIB" ] || { echo "error: $LIB not found; build the project first" >&2; exit 2; }

. "$ROOT/tests/hc-flags.sh"   # HC_QT, hc_qt_*, HC_IMG_LIBS, HC_GL_LIBS, HC_DEPS_*

QT_CFLAGS=$(hc_qt_cflags Qt6Gui Qt6Core)
QT_LIBS=$(hc_qt_libs Qt6Gui Qt6Core)
OCC_INC=/usr/include/opencascade
OCC_LIBS=$(ls /usr/lib/*/libTK*.so 2>/dev/null | sed 's|.*/lib\(TK[^.]*\)\.so|-l\1|' | tr '\n' ' ')

OUT=$(mktemp -d); trap 'rm -rf "$OUT"' EXIT
STATUS=0

for src in "$(dirname "$0")"/*.cpp; do
    name=$(basename "$src" .cpp)
    # shellcheck disable=SC2086
    g++ -std=c++17 -I"$ROOT/src/libhobbycad" -I"$OCC_INC" $QT_CFLAGS $FT_CFLAGS $HC_DEPS_CFLAGS \
        "$src" "$LIB" $HC_DEPS_LIBS $HC_SLVS_LIBS $HC_CURL_LIBS $QT_LIBS $HC_IMG_LIBS $HC_GL_LIBS $OCC_LIBS $FT_LIBS -o "$OUT/$name" || { STATUS=1; continue; }
    "$OUT/$name" "$OUT/$name.data" || STATUS=1
done

if [ "$STATUS" -eq 0 ]; then echo "project tests: ALL PASS"; else echo "project tests: FAILURES"; fi
exit "$STATUS"
