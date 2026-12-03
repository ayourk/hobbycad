#!/bin/sh
# =====================================================================
#  tests/headers/run.sh — header hygiene checks
#  SPDX-License-Identifier: GPL-3.0-only
# =====================================================================
#  Pure text checks, no compilation. They catch a class of bug that
#  compiles and links cleanly and then crashes at run time.
#
#  The one that motivated this: feature.h selected FeatureData's
#  `properties` member with #if HOBBYCAD_HAS_QT but never included
#  types.h, which is what DEFINES that macro. An undefined macro reads
#  as 0 to the preprocessor, so the struct's layout depended on whether
#  some earlier header happened to pull types.h in first. Two
#  translation units disagreed about what a FeatureData was: an ODR
#  violation that crashed as one, moving a QJsonObject that the other
#  side had built as an nlohmann::json.
#
#  Usage:  tests/headers/run.sh
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
LIB="$ROOT/src/libhobbycad"
fails=0

check() {
    if [ "$1" = "0" ]; then
        printf '  [PASS] %s\n' "$2"
    else
        printf '  [FAIL] %s\n' "$2"
        fails=$((fails + 1))
    fi
}

# ---- Every header that BRANCHES on HOBBYCAD_HAS_QT must include the
#      header that defines it. types.h is the definition itself.
# A check over nothing passes, so each one first confirms that what it
# inspects is there: a moved directory or a renamed header must fail here,
# not turn the check into one that cannot fail.
offenders=""
branching=0
for f in $(find "$LIB/hobbycad" -name '*.h'); do
    case "$f" in */types.h) continue ;; esac
    grep -q 'HOBBYCAD_HAS_QT' "$f" || continue
    branching=$((branching + 1))
    # Any include of types.h, by whatever relative spelling.
    if ! grep -Eq '#include[[:space:]]*[<"].*types\.h[>"]' "$f"; then
        offenders="$offenders ${f#$ROOT/}"
    fi
done
if [ "$branching" -eq 0 ]; then
    check 1 "found the headers that branch on HOBBYCAD_HAS_QT (none under $LIB/hobbycad)"
elif [ -n "$offenders" ]; then
    printf '         offenders:%s\n' "$offenders"
    check 1 "every header branching on HOBBYCAD_HAS_QT includes types.h"
else
    check 0 "every header branching on HOBBYCAD_HAS_QT includes types.h"
fi

# ---- document_undo.h must not reach OCCT.
#      It is included widely for plain undo bookkeeping; pulling in the
#      3D kernel made a test that needed neither OCCT headers nor OCCT
#      libraries suddenly need both. The project-object commands live in
#      project_undo.h precisely so only their users pay that cost.
if [ ! -f "$LIB/hobbycad/document_undo.h" ]; then
    check 1 "document_undo.h exists to be checked"
elif grep -Eq '#include[[:space:]]*[<"](project\.h|body\.h|TopoDS)' "$LIB/hobbycad/document_undo.h"; then
    check 1 "document_undo.h stays free of project.h and OCCT"
else
    check 0 "document_undo.h stays free of project.h and OCCT"
fi

# ---- The front-end support layer has two tiers, and includes go one way.
#      The arrangement tier (hobbycad/layout/: where HobbyCAD puts things)
#      may use the capability tier (what exists and what it does), never
#      the reverse, so a front end with a layout of its own can drop the
#      arrangement and keep everything else.
offenders=""
scanned=0
for f in $(find "$LIB" -name '*.h' -o -name '*.cpp'); do
    case "$f" in */layout/*) continue ;; esac
    scanned=$((scanned + 1))
    if grep -Eq '#include[[:space:]]*[<"]([^>"]*/)?layout/' "$f"; then
        offenders="$offenders ${f#$ROOT/}"
    fi
done
if [ "$scanned" -eq 0 ] || [ ! -d "$LIB/hobbycad/layout" ]; then
    check 1 "found the library sources and its layout/ tier to check"
elif [ -n "$offenders" ]; then
    printf '         offenders:%s\n' "$offenders"
    check 1 "nothing in the library outside layout/ includes the arrangement tier"
else
    check 0 "nothing in the library outside layout/ includes the arrangement tier"
fi

# ---- String and character literals in the library are ASCII.
#      The Qt-free library build has no /utf-8 on MSVC (Qt's targets add
#      it; the library alone does not), and there a literal "90°" or U'′'
#      is read in the system code page. Spell such text as UTF-8 escapes
#      ("90\xC2\xB0", U'′'), as units.h does. Comments may be UTF-8.
offenders=$(python3 - "$LIB" <<'EOF'
import pathlib, sys
bad = []
scanned = 0
for path in sorted(pathlib.Path(sys.argv[1]).rglob("*")):
    if path.suffix not in (".h", ".cpp"):
        continue
    scanned += 1
    in_block = False
    for n, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        i, quote = 0, None
        while i < len(line):
            ch = line[i]
            if in_block:
                if line.startswith("*/", i):
                    in_block = False
                    i += 1
            elif quote:
                if ch == "\\":
                    i += 1
                elif ch == quote:
                    quote = None
                elif ord(ch) > 0x7F:
                    bad.append(f"{path.name}:{n}")
                    break
            elif line.startswith("//", i):
                break
            elif line.startswith("/*", i):
                in_block = True
                i += 1
            elif ch in "\"'":
                quote = ch
            i += 1
print(" ".join(bad) if scanned else "NO-SOURCES")
EOF
)
if [ "$offenders" = "NO-SOURCES" ]; then
    check 1 "found library sources to scan for non-ASCII literals"
elif [ -n "$offenders" ]; then
    printf '         offenders: %s\n' "$offenders"
    check 1 "string and character literals in the library are ASCII"
else
    check 0 "string and character literals in the library are ASCII"
fi

# ---- Every suite is either run against a library-only build or left
#      out on purpose. tests/library-suites.txt lists the first and names
#      the second in its "Left out" block; a new directory in neither would
#      run in the package build but be skipped by the library-only one
#      without anyone having decided so.
LIST="$ROOT/tests/library-suites.txt"
unclassified=""
if [ ! -f "$LIST" ]; then
    check 1 "tests/library-suites.txt exists"
else
    for d in "$ROOT"/tests/*/; do
        s=$(basename "$d")
        grep -qx "$s" "$LIST" && continue
        grep -Eq "^#   $s[[:space:]]" "$LIST" && continue
        unclassified="$unclassified $s"
    done
    if [ -n "$unclassified" ]; then
        printf '         unclassified:%s\n' "$unclassified"
        check 1 "every tests/ suite is listed in library-suites.txt or left out there by name"
    else
        check 0 "every tests/ suite is listed in library-suites.txt or left out there by name"
    fi
fi

printf '\n'
if [ $fails -eq 0 ]; then
    echo "ALL PASS (0 failure(s))"
    echo "headers tests: ALL PASS"
else
    echo "FAILURES ($fails failure(s))"
    echo "headers tests: FAILURES"
    exit 1
fi
