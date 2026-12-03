#!/bin/sh
# =====================================================================
#  tests/version/run.sh — every spelling of the version
#  SPDX-License-Identifier: GPL-3.0-only
# =====================================================================
#  cmake/HobbyCADVersion.cmake is the only place the release and nightly
#  spellings are made (the workflows run it with -P, the build includes
#  it), so a wrong field there ships in every package at once. This
#  suite runs it as the workflows do, then includes it in a scratch
#  project as the build does. Needs only cmake; the build argument is
#  accepted for consistency with the other suites and ignored.
#
#  Usage:  tests/version/run.sh [path/to/build]
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
MOD="$ROOT/cmake/HobbyCADVersion.cmake"
OUT=$(mktemp -d); trap 'rm -rf "$OUT"' EXIT
fails=0

check() {
    if [ "$1" = "$2" ]; then
        printf '  [PASS] %s\n' "$3"
    else
        printf '  [FAIL] %s: got "%s", expected "%s"\n' "$3" "$1" "$2"
        fails=$((fails + 1))
    fi
}

# The base, read the way the module reads it.
BASE=$(sed -nE 's/^[[:space:]]*VERSION[[:space:]]+([0-9]+\.[0-9]+\.[0-9]+).*/\1/p' "$ROOT/CMakeLists.txt" | head -1)
MAJOR=${BASE%%.*}; REST=${BASE#*.}; MINOR=${REST%%.*}; PATCH=${REST#*.}

field() {   # field <stamp> <key>
    env -u HOBBYCAD_NIGHTLY cmake -DHOBBYCAD_NIGHTLY="$1" -DFIELD="$2" -P "$MOD"
}

echo "release ($BASE)"
check "$(field '' base)"    "$BASE"                 "base"
check "$(field '' nightly)" ""                      "no nightly stamp"
check "$(field '' full)"    "$BASE"                 "full is the base"
check "$(field '' display)" "$BASE"                 "display is the base"
check "$(field '' file)"    "$BASE"                 "file names carry the base"
check "$(field '' win4)"    "$MAJOR.$MINOR.$PATCH.0" "Windows gets a fourth field of 0"
check "$(field '' msi)"     "$BASE"                 "MSI version is the base"
check "$(field '' bundle)"  "$BASE"                 "bundle version is the base"
check "$(field '' tag)"     "v$BASE"                "tag is v<base>"

echo "nightly 2026.10.07"
S=2026.10.07
check "$(field $S full)"    "$BASE.2026.10.07"            "full keeps the leading zeros"
check "$(field $S display)" "Nightly 2026.10.07 ($BASE)"  "display leads with the date"
check "$(field $S file)"    "nightly-2026.10.07"          "file name part"
check "$(field $S win4)"    "2026.10.7.0"                 "Windows: numbers, no leading zero, build 0"
check "$(field $S msi)"     "26.10.07"                    "MSI: two-digit year, fits 255.255.65535"
check "$(field $S bundle)"  "2026.10.07"                  "macOS bundle version: three fields"
check "$(field $S tag)"     "znightly-2026.10.07"         "history tag sorts after the v tags"

echo "second build of the day, 2026.10.07.1"
S=2026.10.07.1
check "$(field $S full)"    "$BASE.2026.10.07.1"          "full carries .1"
check "$(field $S win4)"    "2026.10.7.1"                 "Windows carries the build number"
check "$(field $S msi)"     "26.10.07"                    "MSI has no room for it"
check "$(field $S bundle)"  "2026.10.07"                  "nor does the bundle version"
check "$(field $S tag)"     "znightly-2026.10.07.1"       "tag carries .1"

echo "refusals"
refused() {   # refused <stamp> <what>
    if env -u HOBBYCAD_NIGHTLY cmake -DHOBBYCAD_NIGHTLY="$1" -DFIELD=full -P "$MOD" >/dev/null 2>&1; then
        check accepted refused "$2"
    else
        check refused refused "$2"
    fi
}
refused 2026.1.07        "a one-digit month"
refused 2026.10.7        "a one-digit day"
refused 26.10.07         "a two-digit year"
refused 2026.13.01       "month 13"
refused 2026.10.00       "day 0"
refused 2026.10.32       "day 32"
refused 2026.10.07.0     "build 0 (the first build has no number)"
refused 2026.10.07.01    "a build number with a leading zero"
refused 2026.10.07.65536 "a build number Windows cannot store"
refused 2026-10-07       "dashes"
refused nightly          "a word"
if env -u HOBBYCAD_NIGHTLY cmake -DFIELD=nope -P "$MOD" >/dev/null 2>&1; then
    check accepted refused "an unknown FIELD"
else
    check refused refused "an unknown FIELD"
fi

echo "the whole list"
env -u HOBBYCAD_NIGHTLY cmake -DHOBBYCAD_NIGHTLY=2026.10.07 -DOUT="$OUT/out.txt" -P "$MOD"
check "$(wc -l < "$OUT/out.txt" | tr -d ' ')" 9 "OUT gets one line per key"
check "$(grep '^display=' "$OUT/out.txt")" "display=Nightly 2026.10.07 ($BASE)" "a value with spaces survives"
check "$(HOBBYCAD_NIGHTLY=2026.10.08 cmake -DFIELD=full -P "$MOD")" "$BASE.2026.10.08" "the environment is read"

echo "configure mode"
mkdir -p "$OUT/proj"
cat > "$OUT/proj/CMakeLists.txt" <<EOF
cmake_minimum_required(VERSION 3.20)
project(T VERSION 4.5.6 LANGUAGES NONE)
include("$MOD")
file(WRITE "\${CMAKE_BINARY_DIR}/v.txt" "\${HOBBYCAD_VERSION_FULL}|\${HOBBYCAD_VERSION_DISPLAY}")
EOF
conf() { cmake -S "$OUT/proj" -B "$OUT/b$1" "$@" >/dev/null 2>&1 && cat "$OUT/b$1/v.txt"; }
check "$(env -u HOBBYCAD_NIGHTLY sh -c "cmake -S '$OUT/proj' -B '$OUT/b1' >/dev/null 2>&1 && cat '$OUT/b1/v.txt'")" \
      "4.5.6|4.5.6" "no stamp: the project's own version"
check "$(HOBBYCAD_NIGHTLY=2026.10.07 sh -c "cmake -S '$OUT/proj' -B '$OUT/b2' >/dev/null 2>&1 && cat '$OUT/b2/v.txt'")" \
      "4.5.6.2026.10.07|Nightly 2026.10.07 (4.5.6)" "the environment's stamp"
check "$(HOBBYCAD_NIGHTLY=2026.10.07 sh -c "cmake -S '$OUT/proj' -B '$OUT/b3' -DHOBBYCAD_NIGHTLY=2026.10.09 >/dev/null 2>&1 && cat '$OUT/b3/v.txt'")" \
      "4.5.6.2026.10.09|Nightly 2026.10.09 (4.5.6)" "-D wins over the environment"
# A build tree configured as a nightly and configured again without the
# stamp is a release build again: nothing was remembered in the cache.
check "$(env -u HOBBYCAD_NIGHTLY sh -c "cmake -S '$OUT/proj' -B '$OUT/b2' >/dev/null 2>&1 && cat '$OUT/b2/v.txt'")" \
      "4.5.6|4.5.6" "a reconfigure without the stamp is a release again"
if HOBBYCAD_NIGHTLY=bad cmake -S "$OUT/proj" -B "$OUT/b4" >/dev/null 2>&1; then
    check accepted refused "a bad stamp stops the configure"
else
    check refused refused "a bad stamp stops the configure"
fi

if [ "$fails" -eq 0 ]; then echo "version tests: ALL PASS"; else echo "version tests: FAILURES ($fails)"; fi
[ "$fails" -eq 0 ]
