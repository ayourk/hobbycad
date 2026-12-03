# =====================================================================
#  CMakeLists.txt — HobbyCAD Top-Level Build
# =====================================================================
#
#  Top-level CMakeLists.txt
#
#  Build targets:
#    libhobbycad:    Reusable core library (geometry, file I/O)
#    hobbycad:       Application executable (GUI + CLI modes)
#
#  Usage:
#    cmake --preset linux-debug
#    cmake --build --preset linux-debug
#    ./build/src/hobbycad/hobbycad
#
#  Available presets: linux-debug, linux-release, linux-appimage,
#    macos-debug, macos-release, msys2-debug, msys2-release,
#    msvc-debug, msvc-release, linux-translations, macos-translations
#
#  See CMakePresets.json for full list. Manual configure:
#    cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
#
#  Options:
#    -DHOBBYCAD_CORE_LINKAGE=STATIC|SHARED|OBJECT  (default: STATIC)
#
# =====================================================================

cmake_minimum_required(VERSION 3.20)

# Oldest macOS the app supports; Info.plist declares the same value and the vcpkg
# triplets build dependencies for it. Must be set before project(). Left unset,
# clang targets the build machine's own macOS and the app will not launch on
# anything older. An explicit -DCMAKE_OSX_DEPLOYMENT_TARGET or a
# MACOSX_DEPLOYMENT_TARGET in the environment (Homebrew sets it to the local
# macOS) still wins.
if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET AND NOT DEFINED ENV{MACOSX_DEPLOYMENT_TARGET})
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

project(HobbyCAD
    VERSION   0.0.1
    LANGUAGES CXX
)

# Every other spelling of the version (a nightly build's stamp, the
# Windows, MSI and macOS forms) comes from this one module; the workflows
# run the same file with -P. See its header.
include(cmake/HobbyCADVersion.cmake)
# The commit this build is from (About, the update check), and where the
# update check looks: the one place that names the release feed.
include(cmake/HobbyCADGit.cmake)
include(cmake/HobbyCADUpdates.cmake)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Export compile commands for IDE integration
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Enable Qt's Meta-Object Compiler for signals/slots
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# ---- Build options --------------------------------------------------

set(HOBBYCAD_CORE_LINKAGE "STATIC" CACHE STRING
    "Core library linkage type: STATIC, SHARED, or OBJECT")
set_property(CACHE HOBBYCAD_CORE_LINKAGE PROPERTY
    STRINGS "STATIC" "SHARED" "OBJECT")

# Validate the linkage option
if(NOT HOBBYCAD_CORE_LINKAGE MATCHES "^(STATIC|SHARED|OBJECT)$")
    message(FATAL_ERROR
        "Invalid HOBBYCAD_CORE_LINKAGE: '${HOBBYCAD_CORE_LINKAGE}'. "
        "Must be STATIC, SHARED, or OBJECT.")
endif()

option(HOBBYCAD_BUILD_APP
    "Build the HobbyCAD application (requires Qt6 >= 6.4.2)" ON)

# A LAYERING TEST, not a product. The command line is a front end that
# ties closely to libhobbycad, and building it alone (with the
# application off) proves the command layer needs neither Qt nor a GUI.
# The shipped packages contain the application, which reaches the same
# commands; this target is never installed and is off by default so an
# ordinary build does not pay for it.
option(HOBBYCAD_BUILD_CLI
    "Build the command line alone, a test that it needs no Qt (not packaged)" OFF)

# ---- Qt detection ----------------------------------------------------
#  Probe for Qt 6.4.2+ early.  If not found (or too old), automatically
#  disable the GUI build and fall back to a library-only build.

set(HOBBYCAD_MIN_QT_VERSION "6.4.2")

# Qt6's cmake config references Threads::Threads, so find it first
find_package(Threads REQUIRED)

if(HOBBYCAD_BUILD_APP)
    find_package(Qt6 ${HOBBYCAD_MIN_QT_VERSION} QUIET COMPONENTS Core)
    if(NOT Qt6_FOUND)
        message(STATUS "Qt6 >= ${HOBBYCAD_MIN_QT_VERSION} not found; disabling GUI, building library only")
        set(HOBBYCAD_BUILD_APP OFF)
    endif()
endif()

message(STATUS "HobbyCAD ${HOBBYCAD_VERSION_DISPLAY}")
message(STATUS "Core library linkage: ${HOBBYCAD_CORE_LINKAGE}")
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "Build application: ${HOBBYCAD_BUILD_APP}")
message(STATUS "Build command line: ${HOBBYCAD_BUILD_CLI}")
if(Qt6_FOUND)
    message(STATUS "Qt version: ${Qt6_VERSION}")
else()
    message(STATUS "Qt version: not found")
endif()

# ---- Platform: silence macOS OpenGL deprecation warnings ------------

if(APPLE)
    add_definitions(-DGL_SILENCE_DEPRECATION)
endif()

# ---- Platform: expose POSIX math constants on Windows ---------------
#  OCCT headers use M_PI / M_PI_2 which are POSIX extensions, not
#  defined by default under strict C++ on MSVC or MinGW.

if(WIN32)
    add_compile_definitions(_USE_MATH_DEFINES)
endif()

# ---- Subdirectories -------------------------------------------------

add_subdirectory(src/libhobbycad)

# src/hobbycad holds the application AND the command-line front end, so
# the directory is entered when either one is being built. The GUI target
# inside it stays gated on HOBBYCAD_BUILD_APP.
if(HOBBYCAD_BUILD_APP OR HOBBYCAD_BUILD_CLI)
    add_subdirectory(src/hobbycad)
endif()

