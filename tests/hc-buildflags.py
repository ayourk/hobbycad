#!/usr/bin/env python3
# =====================================================================
#  tests/hc-buildflags.py — a build's own dependency flags, for the suites
#  SPDX-License-Identifier: GPL-3.0-only
# =====================================================================
#  Prints HC_DEPS_CFLAGS, HC_DEPS_LIBS and HC_QPA_LIBS as shell
#  assignments for tests/hc-flags.sh to eval. Read from the build, not
#  the machine: on macOS the dependencies come from a vcpkg tree or
#  Homebrew, and a static vcpkg Qt needs some thirty libraries and
#  frameworks after it that only the build has worked out.
#
#    compile flags   libhobbycad's compile command, whose defines must
#                    match the library a suite links (they change struct
#                    layouts), plus the application's extra include
#                    directories (Qt Widgets and Svg, SDK frameworks)
#    link libraries  the LINK_LIBRARIES of the largest target linking
#                    libhobbycad.a (the application), less the library
#                    itself, which every suite names on its own
#    platform plugin a static Qt has no plugins to load at run time, so
#                    the offscreen platform the GUI suites ask for must
#                    be linked in, with the object that registers it
#
#  Usage:  hc-buildflags.py path/to/build
import glob
import json
import os
import shlex
import sys

PAIRED = ("-isystem", "-iframework", "-I", "-F", "-D")


def command_tokens(entry):
    if "arguments" in entry:
        return entry["arguments"]
    return shlex.split(entry["command"])


def flags_of(tokens, includes_only=False):
    """The -D, -I, -isystem, -F, -iframework and deployment flags, paired."""
    out, i = [], 0
    while i < len(tokens):
        t = tokens[i]
        if t in PAIRED and i + 1 < len(tokens):
            if not (includes_only and t == "-D"):
                out.append((t, tokens[i + 1]))
            i += 2
            continue
        if t.startswith(("-I", "-F")) or (t.startswith("-D") and not includes_only):
            out.append((t,))
        elif t.startswith(("-mmacosx-version-min=", "-isysroot")) and not includes_only:
            out.append((t,))
        i += 1
    return out


def compile_flags(build):
    with open(os.path.join(build, "compile_commands.json")) as f:
        entries = json.load(f)

    def first(marker):
        for e in entries:
            path = e["file"]
            if marker in path and "_autogen" not in path:
                return command_tokens(e)
        return []

    flags = flags_of(first("/src/libhobbycad/"))
    for extra in flags_of(first("/src/hobbycad/"), includes_only=True):
        if extra not in flags:
            flags.append(extra)
    return [part for flag in flags for part in flag]


def link_libraries(build):
    best = []
    with open(os.path.join(build, "build.ninja")) as f:
        for line in f:
            if not line.startswith("  LINK_LIBRARIES = "):
                continue
            tokens = line.split("=", 1)[1].split()
            if any(t.endswith("libhobbycad.a") for t in tokens) and len(tokens) > len(best):
                best = tokens
    libs, dirs = [], []
    for i, t in enumerate(best):
        if t.endswith("libhobbycad.a") or t == "&&" or t == ":":
            continue
        if i and best[i - 1] in ("-framework", "-weak_framework", "-Xlinker"):
            libs.append(t)   # a framework name or linker argument, not a path
            continue
        if not t.startswith("-") and not os.path.isabs(t):
            t = os.path.join(build, t)
        if t.endswith(".a") and os.path.isabs(t):
            d = os.path.dirname(os.path.normpath(t))
            if d not in dirs:
                dirs.append(d)
        libs.append(t)
    # -L for every archive directory, so a suite's own -lslvs or -lwebp
    # resolves to the build's static copy instead of failing to link.
    return ["-L" + d for d in dirs] + libs


def qt_prefix(build):
    with open(os.path.join(build, "CMakeCache.txt")) as f:
        for line in f:
            if line.startswith("Qt6_DIR:PATH=/"):
                # <prefix>/lib/cmake/Qt6
                return os.path.normpath(os.path.join(line.split("=", 1)[1].strip(), "../../.."))
    return None


def offscreen_plugin(build):
    prefix = qt_prefix(build)
    if not prefix:
        return []
    archive = os.path.join(prefix, "plugins/platforms/libqoffscreen.a")
    init = glob.glob(os.path.join(prefix, "plugins/platforms/objects-*/"
                                  "QOffscreenIntegrationPlugin_init/*.o"))
    if not os.path.isfile(archive) or not init:
        return []   # a shared Qt loads the plugin at run time instead
    return [init[0], archive]


def main():
    build = os.path.abspath(sys.argv[1])
    cflags = compile_flags(build)
    qpa = offscreen_plugin(build)
    libs = qpa + link_libraries(build)
    libs += [f for f in cflags if f.startswith("-mmacosx-version-min=")]
    print("HC_DEPS_CFLAGS=" + shlex.quote(" ".join(cflags)))
    print("HC_DEPS_LIBS=" + shlex.quote(" ".join(libs)))
    print("HC_QPA_LIBS=" + shlex.quote(" ".join(qpa)))


if __name__ == "__main__":
    main()
