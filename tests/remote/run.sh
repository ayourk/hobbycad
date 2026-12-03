#!/bin/sh
# =====================================================================
#  tests/remote/run.sh — command access: messages, endpoint, MCP bridge
#  SPDX-License-Identifier: GPL-3.0-only
# =====================================================================
#  Links the built static library; only the command access objects are
#  pulled in, so no Qt or OpenCASCADE is needed. The MCP bridge test runs
#  when python3 is present.
#
#  Usage:  tests/remote/run.sh [path/to/build]
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
LIB=$BUILD/src/libhobbycad/libhobbycad.a
[ -f "$LIB" ] || { echo "error: $LIB not found; build the project first" >&2; exit 2; }

. "$ROOT/tests/hc-flags.sh"   # HC_DEPS_*

OUT=$(mktemp -d); trap 'rm -rf "$OUT"' EXIT
STATUS=0

for src in "$(dirname "$0")"/*.cpp; do
    name=$(basename "$src" .cpp)
    # shellcheck disable=SC2086
    g++ -std=c++17 -I"$ROOT/src/libhobbycad" $HC_DEPS_CFLAGS \
        "$src" "$LIB" $HC_DEPS_LIBS -o "$OUT/$name" \
        || { echo "  [FAIL] $name: cannot run, it did not compile"; STATUS=1; continue; }
    "$OUT/$name" || STATUS=1
done

if command -v python3 >/dev/null 2>&1; then
    python3 "$(dirname "$0")/bridge_test.py" "$ROOT" || STATUS=1
else
    echo "  [FAIL] bridge: python3 not found, so the MCP bridge was not tested"
    STATUS=1
fi

if [ "$STATUS" -eq 0 ]; then echo "remote tests: ALL PASS"; else echo "remote tests: FAILURES"; fi
exit "$STATUS"
