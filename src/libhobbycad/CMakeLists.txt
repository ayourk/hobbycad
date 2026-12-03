# =====================================================================
#  HobbyCAD — src/libhobbycad/CMakeLists.txt — Core Library
# =====================================================================
#
#  Reusable library providing geometry operations, file I/O, and
#  document management.  No GUI dependencies (Qt Core only, no
#  Widgets or OpenGL).
#
#  Linkage type controlled by top-level HOBBYCAD_CORE_LINKAGE option.
#
# =====================================================================

# ---- Dependencies ---------------------------------------------------

find_package(OpenCASCADE REQUIRED)

# Qt is optional for the library.  When found (>= 6.4.2), it enables:
#   - JSON project serialization (QJsonDocument)
#   - Background image loading (QImage)
#   - OpenGL capability probing (QOpenGLContext)
# Without Qt, the library builds as a pure C++ library with these
# features compiled out via #if HOBBYCAD_HAS_QT guards.
find_package(Qt6 ${HOBBYCAD_MIN_QT_VERSION} QUIET COMPONENTS Core Gui OpenGL)
set(HOBBYCAD_LIB_HAS_QT ${Qt6_FOUND})
# The command line's translation tables are generated only for a build
# with no Qt in it at all, and that block lives in src/hobbycad, which
# would otherwise have no way to know.
set(HOBBYCAD_LIB_HAS_QT ${Qt6_FOUND} PARENT_SCOPE)

# nlohmann/json: header-only JSON library used as a Qt-free fallback
# for project serialization, parameter import/export, etc.
find_package(nlohmann_json CONFIG REQUIRED)
# Surface the version to the parent scope so the About dialog can name it.
set(nlohmann_json_VERSION "${nlohmann_json_VERSION}" PARENT_SCOPE)

# Optional EGL for headless OpenGL probing without Qt
set(HOBBYCAD_HAS_EGL FALSE)
if(NOT HOBBYCAD_LIB_HAS_QT)
    find_package(OpenGL COMPONENTS EGL QUIET)
    if(OpenGL_EGL_FOUND)
        set(HOBBYCAD_HAS_EGL TRUE)
        message(STATUS "libhobbycad: EGL found, OpenGL probing enabled without Qt")
    else()
        message(STATUS "libhobbycad: EGL not found, OpenGL probing will return stub data")
    endif()
endif()

# The update check's fetch (update_check.cpp): libcurl, which brings each
# platform's own TLS (Schannel, the macOS system library, OpenSSL or GnuTLS)
# and no Qt. Optional unless HOBBYCAD_UPDATE_CHECK is ON; without it the
# check's logic is still built and a check says it isn't available.
set(HOBBYCAD_HAS_CURL FALSE)
if(NOT HOBBYCAD_UPDATE_CHECK STREQUAL "OFF" AND NOT HOBBYCAD_UPDATE_FEED_URL STREQUAL "")
    if(HOBBYCAD_UPDATE_CHECK STREQUAL "ON")
        find_package(CURL REQUIRED)
    else()
        find_package(CURL QUIET)
    endif()
    if(CURL_FOUND)
        set(HOBBYCAD_HAS_CURL TRUE)
        message(STATUS "libhobbycad: libcurl ${CURL_VERSION_STRING} found, update check enabled")
    else()
        message(STATUS "libhobbycad: libcurl not found, update check disabled")
        message(STATUS "  Install: sudo apt install libcurl4-openssl-dev")
    endif()
else()
    message(STATUS "libhobbycad: update check off (HOBBYCAD_UPDATE_CHECK or an empty feed URL)")
endif()

# Required: HobbyCAD's fork of the SolveSpace solver, libslvshc (or, until
# 3.3hc, the fork's libslvs). cmake/FindSlvs.cmake refuses stock libslvs,
# whose Slvs_System layout differs, and says why.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
find_package(Slvs REQUIRED)
set(HAVE_SLVS TRUE)
string(REPLACE ";" " " _slvs_features "${Slvs_FEATURES}")
message(STATUS "libhobbycad: solver lib${Slvs_LIBRARY_NAME} ${Slvs_VERSION} (${Slvs_HEADER})")
message(STATUS "libhobbycad: solver features: ${_slvs_features}")
unset(_slvs_features)

# Export HAVE_SLVS to parent scope so GUI knows solver is available
set(LIBHOBBYCAD_HAVE_SLVS TRUE PARENT_SCOPE)

# ---- Source files ----------------------------------------------------

set(LIBHOBBYCAD_SOURCES
    core.cpp
    document.cpp
    brep_io.cpp
    step_io.cpp
    stl_io.cpp
    obj_io.cpp
    parameters.cpp
    crashhandler.cpp
    opengl_info.cpp
    gl_diagnostics.cpp
    occt_viewer_probe.cpp
    project.cpp
    # Is there a newer HobbyCAD (the release feed, cmake/HobbyCADUpdates.cmake)
    update_check.cpp
    # Command access (another program sending command lines)
    remote/command_protocol.cpp
    remote/local_command_server.cpp
    # View commands (camera, viewport) and the front end's side of them
    view/camera.cpp
    plane_frame.cpp
    file_format.cpp
    # Geometry module
    geometry/types.cpp
    geometry/intersections.cpp
    geometry/utils.cpp
    geometry/algorithms.cpp
    # Sketch module
    sketch/entity.cpp
    sketch/constraint.cpp
    sketch/operations.cpp
    sketch/slotpath.cpp
    sketch/pattern.cpp
    sketch/pathwalk.cpp
    sketch/deform.cpp
    sketch/pattern_regen.cpp
    sketch/patterns.cpp
    sketch/transform.cpp
    sketch/profiles.cpp
    sketch/solver.cpp
    sketch/queries.cpp
    sketch/export.cpp
    sketch/dxf_import.cpp
    sketch/background.cpp
    sketch/parsing.cpp
    sketch/group.cpp
    document_undo.cpp
    project_undo.cpp
    project_session.cpp
    browser.cpp
    commands.cpp
    bindings.cpp
    settings_schema.cpp
    layout/arrangement.cpp
    layout/customization.cpp
    naming.cpp
    sketch/undo.cpp
    sketch/snap.cpp
    sketch/inference.cpp
    sketch/handles.cpp
    sketch/decomposition.cpp
    sketch/dimension_field.cpp
    sketch/bezier.cpp
    sketch/align.cpp
    sketch/properties.cpp
    sketch/property_schema.cpp
    sketch/edit_session.cpp
    sketch/dimension_input.cpp
    sketch/placement.cpp
    sketch/placement_arc.cpp
    sketch/placement_circle.cpp
    sketch/placement_ellipse.cpp
    sketch/placement_line.cpp
    sketch/placement_polygon.cpp
    sketch/placement_rectangle.cpp
    sketch/placement_slot.cpp
    sketch/placement_spline.cpp
    sketch/view.cpp
    sketch/pick.cpp
    sketch/selection.cpp
    sketch/handle_drag.cpp
    sketch/transform_form.cpp
    project_files.cpp
    locale.cpp
    working_dir.cpp
    # BREP module
    brep/operations.cpp
    brep/fit.cpp
    brep/slice.cpp
    brep/mesh_to_step.cpp
)

set(LIBHOBBYCAD_HEADERS
    hobbycad/core.h
    hobbycad/document.h
    hobbycad/brep_io.h
    hobbycad/step_io.h
    hobbycad/stl_io.h
    hobbycad/obj_io.h
    hobbycad/parameters.h
    hobbycad/crashhandler.h
    hobbycad/opengl_info.h
    hobbycad/gl_diagnostics.h
    hobbycad/occt_failure.h
    hobbycad/remote/command_protocol.h
    hobbycad/remote/local_command_server.h
    hobbycad/view/camera.h
    hobbycad/occt_gl_info.h
    hobbycad/project.h
    hobbycad/project_undo.h
    hobbycad/project_session.h
    hobbycad/commands.h
    hobbycad/bindings.h
    hobbycad/settings_schema.h
    hobbycad/layout/arrangement.h
    hobbycad/layout/customization.h
    hobbycad/base64.h
    hobbycad/image_buffer.h
    # Geometry module
    hobbycad/geometry/types.h
    hobbycad/geometry/intersections.h
    hobbycad/geometry/utils.h
    hobbycad/geometry/algorithms.h
    # Sketch module
    hobbycad/sketch/entity.h
    hobbycad/sketch/slotpath.h
    hobbycad/sketch/constraint.h
    hobbycad/sketch/operations.h
    hobbycad/sketch/pattern.h
    hobbycad/sketch/pathwalk.h
    hobbycad/sketch/deform.h
    hobbycad/sketch/pattern_regen.h
    hobbycad/sketch/patterns.h
    hobbycad/sketch/transform.h
    hobbycad/sketch/profiles.h
    hobbycad/sketch/solver.h
    hobbycad/sketch/queries.h
    hobbycad/sketch/export.h
    hobbycad/sketch/background.h
    hobbycad/sketch/group.h
    hobbycad/sketch/undo.h
    hobbycad/sketch/snap.h
    hobbycad/sketch/handles.h
    hobbycad/sketch/decomposition.h
    hobbycad/sketch/dimension_field.h
    hobbycad/sketch/property_schema.h
    hobbycad/sketch/edit_session.h
    hobbycad/sketch/dimension_input.h
    hobbycad/sketch/placement.h
    hobbycad/sketch/view.h
    hobbycad/sketch/pick.h
    hobbycad/sketch/selection.h
    hobbycad/sketch/handle_drag.h
    hobbycad/sketch/transform_form.h
    hobbycad/project_files.h
    hobbycad/locale.h
    hobbycad/working_dir.h
    # BREP module
    hobbycad/brep/operations.h
    hobbycad/brep/fit.h
    hobbycad/brep/slice.h
    hobbycad/brep/mesh_to_step.h
)

# ---- Library target --------------------------------------------------

# GL failure diagnostics: one fact gatherer per platform, chosen here so
# that no source file carries another platform's code
# (gl_diagnostics.h explains the split).
# gl_facts_common is shared by every gatherer but Windows's.
if(WIN32)
    list(APPEND LIBHOBBYCAD_SOURCES gl_facts_windows.cpp)
elseif(APPLE)
    list(APPEND LIBHOBBYCAD_SOURCES gl_facts_macos.cpp gl_facts_common.cpp gl_facts_common.h)
elseif(UNIX)
    list(APPEND LIBHOBBYCAD_SOURCES gl_facts_unix.cpp gl_facts_common.cpp gl_facts_common.h)
else()
    list(APPEND LIBHOBBYCAD_SOURCES gl_facts_other.cpp gl_facts_common.cpp gl_facts_common.h)
endif()

add_library(hobbycad-lib ${HOBBYCAD_CORE_LINKAGE}
    ${LIBHOBBYCAD_SOURCES}
    ${LIBHOBBYCAD_HEADERS}
)

# Output file is named "libhobbycad" (not "libhobbycad-lib")
set_target_properties(hobbycad-lib PROPERTIES
    OUTPUT_NAME hobbycad
)

target_include_directories(hobbycad-lib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
        $<INSTALL_INTERFACE:include>
)

# The version strings version() and displayVersion() return, written by
# CMake into a header only core.cpp includes (private, never installed).
configure_file(version_info.h.in
    "${CMAKE_CURRENT_BINARY_DIR}/generated/hobbycad_version_info.h" @ONLY)
target_include_directories(hobbycad-lib PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/generated")

# SYSTEM has to come before the first visibility keyword. Written after
# one, CMake took it for a directory name and every compile line carried
# a bogus -I<source>/SYSTEM, while OCCT was included non-system and its
# warnings were ours to read.
target_include_directories(hobbycad-lib SYSTEM PRIVATE
    ${OpenCASCADE_INCLUDE_DIR}
)

# OCCT libraries needed by the core (no visualization)
#
# OCCT 7.8+ reorganized data exchange libraries under the TKDE prefix:
#   TKSTEP    → TKDESTEP       TKXDESTEP → merged into TKDESTEP
#   TKIGES    → TKDEIGES       TKXDEIGES → merged into TKDEIGES
#   TKSTL     → TKDESTL        TKXSBase  → removed
#   TKXCAF    → TKDEXCAF
#
# We use OpenCASCADE_DataExchange_LIBRARIES (set by find_package) to
# detect which libraries are available.  This is more reliable than
# checking CMake targets, which may not be defined on all platforms.
#
# Checked against OCCT 8.0.1: the toolkit names this file links are IDENTICAL
# in 7.9.x and 8.0.x, so nothing here needs a version branch.  Note that
# TKDEXCAF and TKDERWMESH (the "new" names in the table above) exist in
# NEITHER version; occt_pick_lib falls back to TKXCAF/TKRWMesh, which is why
# it must keep tolerating a missing NEW name rather than assuming the rename
# happened.  find_package(OpenCASCADE) is deliberately left unversioned, as
# are the libocct-*-dev build-deps in debian/control, so both majors resolve.
# Source-level compatibility with 7.x is exercised by the Debian 12 CI leg,
# which builds against Debian's OpenCASCADE 7.6.3, and by the MSYS2 build on
# MSYS2's packaged OpenCASCADE; every other Linux package builds the pinned
# 8.0.1+p1. The message accessor that differs between the majors lives in
# hobbycad/occt_failure.h.
#
macro(occt_pick_lib VAR OLD NEW)
    if(OLD IN_LIST OpenCASCADE_DataExchange_LIBRARIES)
        set(${VAR} ${OLD})
    elseif(NEW IN_LIST OpenCASCADE_DataExchange_LIBRARIES)
        set(${VAR} ${NEW})
    elseif(TARGET ${OLD})
        set(${VAR} ${OLD})
    elseif(TARGET ${NEW})
        set(${VAR} ${NEW})
    else()
        # Last resort: assume 7.8+ naming
        set(${VAR} ${NEW})
    endif()
endmacro()

occt_pick_lib(_OCCT_STEP     TKSTEP     TKDESTEP)
occt_pick_lib(_OCCT_IGES     TKIGES     TKDEIGES)
occt_pick_lib(_OCCT_STL      TKSTL      TKDESTL)
occt_pick_lib(_OCCT_XCAF     TKXCAF     TKDEXCAF)
occt_pick_lib(_OCCT_RWMESH   TKRWMesh   TKDERWMESH)

# TKXDESTEP/TKXDEIGES were merged into TKDESTEP/TKDEIGES in 7.8+.
# Only link them if they exist as separate libraries.
set(_OCCT_XDESTEP "")
set(_OCCT_XDEIGES "")
if("TKXDESTEP" IN_LIST OpenCASCADE_DataExchange_LIBRARIES OR TARGET TKXDESTEP)
    set(_OCCT_XDESTEP TKXDESTEP)
endif()
if("TKXDEIGES" IN_LIST OpenCASCADE_DataExchange_LIBRARIES OR TARGET TKXDEIGES)
    set(_OCCT_XDEIGES TKXDEIGES)
endif()

# OBJ reading/writing (RWObj_CafReader) moved from TKRWMesh (7.6) to
# TKDEOBJ (7.8+). TKRWMesh still exists in 7.8+ for other formats, so this
# cannot go through occt_pick_lib (which prefers the old name): link TKDEOBJ
# whenever it exists. Without it the SHARED library build fails to link
# (the static build hid it, since the executable links every OCCT library).
set(_OCCT_OBJ "")
if("TKDEOBJ" IN_LIST OpenCASCADE_DataExchange_LIBRARIES OR TARGET TKDEOBJ)
    set(_OCCT_OBJ TKDEOBJ)
endif()

# TKXSBase was removed in 7.8+; only link if present.
set(_OCCT_XSBASE "")
if("TKXSBase" IN_LIST OpenCASCADE_DataExchange_LIBRARIES OR TARGET TKXSBase)
    set(_OCCT_XSBASE TKXSBase)
endif()

set(HOBBYCAD_OCCT_LIBS
    TKernel TKMath TKG2d TKG3d TKGeomBase TKGeomAlgo
    TKBRep TKTopAlgo TKPrim TKShHealing TKBO TKFillet TKOffset TKMesh
    ${_OCCT_STEP} ${_OCCT_STL} ${_OCCT_IGES} ${_OCCT_RWMESH} ${_OCCT_OBJ}
    ${_OCCT_XSBASE} ${_OCCT_XCAF} TKLCAF TKCAF
    ${_OCCT_XDESTEP} ${_OCCT_XDEIGES}
)

target_link_libraries(hobbycad-lib
    PRIVATE
        ${HOBBYCAD_OCCT_LIBS}
        nlohmann_json::nlohmann_json
)

# The GL diagnostics use dlopen() on Unix (in libc on current glibc and the
# BSDs, libdl on older glibc) and the registry, display and toolhelp APIs
# on Windows (user32, gdi32, advapi32, kernel32).
if(WIN32)
    target_link_libraries(hobbycad-lib PRIVATE user32 gdi32 advapi32)
elseif(UNIX AND NOT APPLE)
    target_link_libraries(hobbycad-lib PRIVATE ${CMAKE_DL_LIBS})
endif()

# backtrace()/backtrace_symbols() are in libc on glibc, but on the BSDs they
# live in a separate libexecinfo. crashhandler.cpp guards the include with
# __has_include(<execinfo.h>), which SUCCEEDS on FreeBSD because the header is
# installed, so the code compiles and then fails at link with
# "undefined symbol: backtrace". Testing for the header answers the wrong
# question; test for the symbol and link the library when it is separate.
include(CheckCXXSymbolExists)
check_cxx_symbol_exists(backtrace "execinfo.h" HOBBYCAD_BACKTRACE_IN_LIBC)
if(NOT HOBBYCAD_BACKTRACE_IN_LIBC)
    find_library(HOBBYCAD_EXECINFO_LIBRARY execinfo)
    if(HOBBYCAD_EXECINFO_LIBRARY)
        target_link_libraries(hobbycad-lib PRIVATE ${HOBBYCAD_EXECINFO_LIBRARY})
        message(STATUS "backtrace(): linking ${HOBBYCAD_EXECINFO_LIBRARY}")
    else()
        message(STATUS "backtrace(): not in libc and no libexecinfo; "
                       "crash reports will omit the stack")
    endif()
endif()

# Conditionally link Qt when available
if(HOBBYCAD_LIB_HAS_QT)
    target_link_libraries(hobbycad-lib
        PUBLIC
            Qt6::Core
            Qt6::Gui
            Qt6::OpenGL
    )
    # qtimageformats: runtime plugin for additional formats (WebP, TIFF, etc.)
    # No linking needed; Qt discovers imageformat plugins automatically at runtime.
    # We just check whether the WebP plugin is available and report status.
    # The plugin is libqwebp.so on Linux, qwebp.dll on Windows (MSYS2 keeps
    # plugins under share/qt6) and libqwebp.dylib on macOS.
    find_file(_WEBP_PLUGIN NAMES libqwebp.so qwebp.dll libqwebp.dylib
        PATHS "${QT6_INSTALL_PREFIX}/plugins/imageformats"
              "${QT6_INSTALL_PREFIX}/share/qt6/plugins/imageformats"
              "/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}/qt6/plugins/imageformats"
        NO_DEFAULT_PATH)
    if(_WEBP_PLUGIN)
        message(STATUS "libhobbycad: Qt ${Qt6_VERSION} enabled (JSON, image, OpenGL support)")
        message(STATUS "libhobbycad: Qt WebP plugin found, WebP image support enabled")
    else()
        message(STATUS "libhobbycad: Qt ${Qt6_VERSION} enabled (JSON, image, OpenGL support)")
        message(STATUS "libhobbycad: Qt WebP plugin NOT found; install qtimageformats for WebP")
        message(STATUS "  Ubuntu: sudo apt install qt6-image-formats-plugins")
    endif()
    unset(_WEBP_PLUGIN CACHE)
else()
    message(STATUS "libhobbycad: Qt not found, building with nlohmann/json fallback")

    # stb_image: header-only image loader for background image support.
    # Only needed without Qt (the Qt path uses QImage/QImageReader).
    # Provides: image_buffer.cpp with stb_image decoding.
    find_path(STB_INCLUDE_DIR stb/stb_image.h
        HINTS /usr/include /usr/local/include)
    if(STB_INCLUDE_DIR)
        target_sources(hobbycad-lib PRIVATE image_buffer.cpp)
        target_include_directories(hobbycad-lib SYSTEM PRIVATE ${STB_INCLUDE_DIR})
        target_compile_definitions(hobbycad-lib PRIVATE HOBBYCAD_HAS_STB_IMAGE=1)
        # stb_image is header-only and carries no version macro, so the fact
        # of its presence is all that can honestly be reported.
        set(HOBBYCAD_ABOUT_STB "present" PARENT_SCOPE)
        message(STATUS "libhobbycad: stb_image found, background image support enabled")
    else()
        message(STATUS "libhobbycad: stb_image not found, background image loading disabled")
        message(STATUS "  Install: sudo apt install libstb-dev")
    endif()

    # libwebp: optional WebP image format support.
    # Only needed without Qt (the Qt path can use qtimageformats for WebP).
    if(PkgConfig_FOUND)
        pkg_check_modules(LIBWEBP IMPORTED_TARGET libwebp)
    endif()
    if(LIBWEBP_FOUND)
        target_link_libraries(hobbycad-lib PRIVATE PkgConfig::LIBWEBP)
        target_compile_definitions(hobbycad-lib PRIVATE HOBBYCAD_HAS_WEBP=1)
        set(HOBBYCAD_ABOUT_WEBP "${LIBWEBP_VERSION}" PARENT_SCOPE)
        message(STATUS "libhobbycad: libwebp found, WebP image support enabled")
    else()
        message(STATUS "libhobbycad: libwebp not found, WebP support disabled")
        message(STATUS "  Install: sudo apt install libwebp-dev")
    endif()

    # Link EGL for headless OpenGL probing without Qt
    if(HOBBYCAD_HAS_EGL)
        target_link_libraries(hobbycad-lib PRIVATE OpenGL::EGL OpenGL::GL)
        target_compile_definitions(hobbycad-lib PRIVATE HOBBYCAD_HAS_EGL=1)
        set(HOBBYCAD_ABOUT_EGL "present" PARENT_SCOPE)
    endif()
endif()

if(HOBBYCAD_HAS_CURL)
    target_link_libraries(hobbycad-lib PRIVATE CURL::libcurl)
    target_compile_definitions(hobbycad-lib PRIVATE HOBBYCAD_HAS_CURL=1)
endif()
# What the test suites, which link the static archive by hand, must add
# (tests/hc-flags.sh): empty when the update check has no fetch.
if(HOBBYCAD_HAS_CURL)
    set(HOBBYCAD_CURL_LINK "${CURL_LIBRARIES}" CACHE INTERNAL "libcurl as the library linked it")
else()
    set(HOBBYCAD_CURL_LINK "" CACHE INTERNAL "libcurl as the library linked it")
endif()

# Link the solver (required for Phase 1)
target_link_libraries(hobbycad-lib PRIVATE Slvs::Slvs)
target_compile_definitions(hobbycad-lib PRIVATE HAVE_SLVS)
# Which solver library this build links, for sketch::solverLibraryName():
# libslvshc, or libslvs for the fork's builds before 3.3hc.
target_compile_definitions(hobbycad-lib PRIVATE "HOBBYCAD_SLVS_LIBRARY=\"lib${Slvs_LIBRARY_NAME}\"")
# FindSlvs requires the fork's fault handoff and drag weights. solver.cpp sees
# every feature macro through slvs.h; the GUI's translation units never
# include it, so the drag-weight macro is propagated PUBLIC for their weight
# paths.
target_compile_definitions(hobbycad-lib PUBLIC SLVS_HAS_DRAG_WEIGHTS=1)
if(Slvs_HAS_ABI_CHECK)
    message(STATUS "libhobbycad: the solver library's ABI is checked at startup")
endif()

# Shared library: export symbols
if(HOBBYCAD_CORE_LINKAGE STREQUAL "SHARED")
    target_compile_definitions(hobbycad-lib
        PUBLIC  HOBBYCAD_SHARED
        PRIVATE HOBBYCAD_BUILDING
    )
    set_target_properties(hobbycad-lib PROPERTIES
        VERSION   ${PROJECT_VERSION}
        SOVERSION ${PROJECT_VERSION_MAJOR}
    )
endif()

# ---- Install rules ---------------------------------------------------

install(TARGETS hobbycad-lib
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
    RUNTIME DESTINATION bin
)

install(DIRECTORY hobbycad/
    DESTINATION include/hobbycad
    FILES_MATCHING PATTERN "*.h"
)

