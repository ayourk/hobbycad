#!/bin/sh
# =====================================================================
#  tests/document/run.sh — document-level undo/redo tests
#  SPDX-License-Identifier: GPL-3.0-only
# =====================================================================
#  Same dependency-free approach as tests/solver/run.sh: link the built
#  static library, no test framework. Build the project first.
#
#  Usage:  tests/document/run.sh [path/to/build]
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
LIB=$BUILD/src/libhobbycad/libhobbycad.a
[ -f "$LIB" ] || { echo "error: $LIB not found; build the project first" >&2; exit 2; }

. "$ROOT/tests/hc-flags.sh"   # HC_QT, hc_qt_*, HC_IMG_LIBS, HC_DEPS_*

QT_CFLAGS=$(hc_qt_cflags Qt6Gui)
QT_LIBS=$(hc_qt_libs Qt6Gui Qt6Core)
OUT=$(mktemp -d); trap 'rm -rf "$OUT"' EXIT

STATUS=0
# Every .cpp here is a test: a file added later runs without editing a list.
for src in "$ROOT/tests/document"/*.cpp; do
    t=$(basename "$src" .cpp)
    printf '\n=== %s ===\n' "$t"
    g++ -std=c++17 -I"$ROOT/src/libhobbycad" $QT_CFLAGS $HC_DEPS_CFLAGS -fPIC \
        -o "$OUT/$t" "$ROOT/tests/document/$t.cpp" "$LIB" $HC_DEPS_LIBS $QT_LIBS $HC_IMG_LIBS \
        || { echo "  [FAIL] $t did not compile"; STATUS=1; continue; }
    "$OUT/$t" || STATUS=1
done

printf '\n'
[ $STATUS -eq 0 ] && echo "document tests: ALL PASS" || echo "document tests: FAILURES"
exit $STATUS
