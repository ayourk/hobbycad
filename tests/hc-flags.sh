# =====================================================================
#  tests/hc-flags.sh — compiler and dependency flags shared by the suites
#  SPDX-License-Identifier: GPL-3.0-only
# =====================================================================
#  Sourced by a suite's run.sh after it sets ROOT and BUILD; not run on
#  its own. Sets:
#
#    HC_QT                1 when the BUILD was configured with Qt
#    hc_qt_cflags/_libs   Qt flags for the named modules, Qt builds only
#    HC_IMG_LIBS          libwebp, which a Qt-free library decodes with
#    HC_GL_LIBS           EGL and GL, which a Qt-free library probes
#                         OpenGL with (when the build found EGL)
#    hc_machine_qt_cflags/_libs
#                         Qt for a suite that links no library
#    HC_DEPS_CFLAGS       the build's own dependency flags, after a
#    HC_DEPS_LIBS         suite's own; empty on Linux, where Qt,
#                         OpenCASCADE and libslvs are system packages
#    HC_QPA_LIBS          a static Qt's offscreen platform plugin
#    HC_SLVS_CFLAGS       the solver library the build found (FindSlvs):
#    HC_SLVS_LIBS         libslvshc, or the fork's libslvs before 3.3hc
#    HC_CURL_LIBS         libcurl, for a suite that reaches the update
#                         check (empty when the build has no fetch)
#
#  HC_DEPS_LIBS goes straight after "$LIB" on a link line: a static
#  dependency must follow the archive that needs it.

# ---- Qt flags follow the BUILD, not this machine ---------------------
# A build configured without Qt compiles libhobbycad with HOBBYCAD_HAS_QT
# 0. Handing the test Qt's cflags anyway would define QT_CORE_LIB, so the
# test would see a different Project and SketchData than the library it
# links against, and the link would fail. Ask the build what it is.
HC_QT=0
if [ -f "$BUILD/CMakeCache.txt" ] && grep -q '^Qt6_DIR:PATH=/' "$BUILD/CMakeCache.txt"; then
    HC_QT=1
fi
hc_qt_cflags() { [ "$HC_QT" = 1 ] || return 0; pkg-config --cflags "$@" 2>/dev/null || true; }
hc_qt_libs()   { [ "$HC_QT" = 1 ] || return 0; pkg-config --libs "$@" 2>/dev/null || true; }
# Without Qt the library decodes images through libwebp directly.
HC_IMG_LIBS=
[ "$HC_QT" = 1 ] || HC_IMG_LIBS=$(pkg-config --libs libwebp 2>/dev/null || echo -lwebp)
# And probes OpenGL through EGL, which it links privately: a static archive
# carries no record of that, so a test linking anything that reaches the
# probe (opengl_info.cpp) must name EGL and GL itself.
HC_GL_LIBS=
if [ "$HC_QT" != 1 ] && [ -f "$BUILD/CMakeCache.txt" ] \
   && grep -q '^OPENGL_egl_LIBRARY:FILEPATH=/' "$BUILD/CMakeCache.txt"; then
    HC_GL_LIBS="-lEGL -lGL"
fi

# ---- The solver library: whatever the build linked ---------------------
# cmake/FindSlvs.cmake records the library file and header directory it
# chose, so a suite links exactly that one: libslvshc (header in slvshc/,
# whose directory must be on the include path) or, before 3.3hc, the
# fork's libslvs, static or shared. A build directory from before FindSlvs
# has neither entry and keeps the old -lslvs.
HC_SLVS_CFLAGS=
HC_SLVS_LIBS=-lslvs
if [ -f "$BUILD/CMakeCache.txt" ]; then
    _hc_slvs_lib=$(sed -n 's/^Slvs_LIBRARY:INTERNAL=//p' "$BUILD/CMakeCache.txt")
    _hc_slvs_inc=$(sed -n 's/^Slvs_INCLUDE_DIR:INTERNAL=//p' "$BUILD/CMakeCache.txt")
    [ -n "$_hc_slvs_lib" ] && HC_SLVS_LIBS=$_hc_slvs_lib
    # Never -I a system directory: it reorders the compiler's own headers.
    case $_hc_slvs_inc in
        ''|/usr/include|/usr/local/include) ;;
        *) HC_SLVS_CFLAGS=-I$_hc_slvs_inc ;;
    esac
    unset _hc_slvs_lib _hc_slvs_inc
fi

# ---- libcurl: the update check's fetch, when the build has one ----------
# Recorded by src/libhobbycad/CMakeLists.txt as it linked it; a static
# archive does not carry it, so a suite reaching update_check.cpp names it.
HC_CURL_LIBS=
if [ -f "$BUILD/CMakeCache.txt" ]; then
    HC_CURL_LIBS=$(sed -n 's/^HOBBYCAD_CURL_LINK:INTERNAL=//p' "$BUILD/CMakeCache.txt" | tr ';' ' ')
fi

hc_machine_qt_cflags() { pkg-config --cflags "$@" 2>/dev/null || true; }
hc_machine_qt_libs()   { pkg-config --libs "$@" 2>/dev/null || true; }
HC_DEPS_CFLAGS=
HC_DEPS_LIBS=
HC_QPA_LIBS=

# ---- macOS: ask the build where everything is ------------------------
# A macOS build takes its dependencies from a vcpkg tree or Homebrew, not
# from system paths, and a static vcpkg Qt needs some thirty libraries
# and frameworks after it. The build already worked that out, so the
# flags come from its compile and link commands (tests/hc-buildflags.py).
# pkg-config is not asked at all, so a Homebrew Qt on the same machine
# cannot be mixed with the build's own.
if [ "$(uname -s)" = Darwin ] && [ -f "$BUILD/compile_commands.json" ] \
   && [ -f "$BUILD/build.ninja" ]; then
    eval "$(python3 "$ROOT/tests/hc-buildflags.py" "$BUILD")"
    hc_qt_cflags() { :; }
    hc_qt_libs()   { :; }
    hc_machine_qt_cflags() { echo "$HC_DEPS_CFLAGS"; }
    hc_machine_qt_libs()   { echo "$HC_DEPS_LIBS"; }
fi
