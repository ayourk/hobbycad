# =====================================================================
#  cmake/HobbyCADVersion.cmake — Every spelling of the version
# =====================================================================
#
#  The version is the VERSION line of project() in CMakeLists.txt. A
#  nightly build adds a stamp, the UTC date it was built:
#
#      HOBBYCAD_NIGHTLY = YYYY.MM.DD, or YYYY.MM.DD.N for build N of
#                         that date (N from 1; the first build has none)
#
#  given as -DHOBBYCAD_NIGHTLY=... or in the environment, the way CI
#  passes it so that every packaging tool's own CMake run sees it. Empty
#  or unset means a release build. Each format then needs its own
#  spelling, and this file is the only place that knows them:
#
#    key      release    nightly 2026.10.07.1         used by
#    base     0.0.1      0.0.1                        macOS short version
#    nightly  (empty)    2026.10.07.1                 front ends: Nightly or not
#    full     0.0.1      0.0.1.2026.10.07.1           version(), deb, rpm, Arch
#    display  0.0.1      Nightly 2026.10.07.1 (0.0.1) "HobbyCAD <display>"
#    file     0.0.1      nightly-2026.10.07.1         file names, HobbyCAD-<file>-...
#    win4     0.0.1.0    2026.10.7.1                  Windows numeric version (4 fields)
#    msi      0.0.1      26.10.07                     MSI ProductVersion (255.255.65535)
#    bundle   0.0.1      2026.10.07                   macOS CFBundleVersion (3 fields)
#    tag      v0.0.1     znightly-2026.10.07.1        git tag
#
#  Nightly versions sort above their base in dpkg, rpm and pacman, so
#  the base must never be released as is: the release after nightlies of
#  0.0.1 is 0.0.2. The leading zeros stay wherever a format stores text,
#  and go only where Windows stores numbers (win4). The MSI and macOS
#  bundle versions have no room for N: builds of the same day share them.
#
#  Two ways in:
#
#    include(cmake/HobbyCADVersion.cmake) after project() sets
#    HOBBYCAD_VERSION_<KEY> (keys upper-cased) for the build.
#
#    cmake [-DFIELD=<key>] [-DOUT=<file>] -P cmake/HobbyCADVersion.cmake
#    reads CMakeLists.txt beside this directory: FIELD prints that one
#    value; otherwise every key=value line is printed, or appended to OUT
#    ($GITHUB_OUTPUT in a workflow).
#
#  SPDX-License-Identifier: GPL-3.0-only
#  Part of HobbyCAD (ayourk/hobbycad)
# =====================================================================

set(_HOBBYCAD_VERSION_KEYS base nightly full display file win4 msi bundle tag)

# hobbycad_version_compute(<base> <stamp>): sets HOBBYCAD_VERSION_<KEY>
# in the caller's scope, or stops with an error naming what is wrong.
function(hobbycad_version_compute base stamp)
    if(NOT base MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)$")
        message(FATAL_ERROR "HobbyCAD version '${base}' is not MAJOR.MINOR.PATCH")
    endif()
    set(win4_base "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${CMAKE_MATCH_3}.0")

    if(stamp STREQUAL "")
        set(nightly "")
        set(full    "${base}")
        set(display "${base}")
        set(file    "${base}")
        set(win4    "${win4_base}")
        set(msi     "${base}")
        set(bundle  "${base}")
        set(tag     "v${base}")
    else()
        if(NOT stamp MATCHES "^([0-9][0-9]([0-9][0-9]))\\.([0-9][0-9])\\.([0-9][0-9])(\\.([1-9][0-9]*))?$")
            message(FATAL_ERROR
                "HOBBYCAD_NIGHTLY '${stamp}' is not YYYY.MM.DD or YYYY.MM.DD.N "
                "(two-digit month and day, N from 1)")
        endif()
        set(year  "${CMAKE_MATCH_1}")
        set(yy    "${CMAKE_MATCH_2}")
        set(month "${CMAKE_MATCH_3}")
        set(day   "${CMAKE_MATCH_4}")
        set(n     "${CMAKE_MATCH_6}")
        math(EXPR m "${month} + 0")
        math(EXPR d "${day} + 0")
        if(m LESS 1 OR m GREATER 12 OR d LESS 1 OR d GREATER 31)
            message(FATAL_ERROR "HOBBYCAD_NIGHTLY '${stamp}' is not a date")
        endif()
        # Windows keeps each numeric field in 16 bits.
        if(n STREQUAL "")
            set(n 0)
        elseif(n GREATER 65535)
            message(FATAL_ERROR "HOBBYCAD_NIGHTLY '${stamp}': build number above 65535")
        endif()
        set(nightly "${stamp}")
        set(full    "${base}.${stamp}")
        set(display "Nightly ${stamp} (${base})")
        set(file    "nightly-${stamp}")
        set(win4    "${year}.${m}.${d}.${n}")
        set(msi     "${yy}.${month}.${day}")
        set(bundle  "${year}.${month}.${day}")
        set(tag     "znightly-${stamp}")
    endif()

    foreach(key IN LISTS _HOBBYCAD_VERSION_KEYS)
        string(TOUPPER "${key}" upper)
        set(HOBBYCAD_VERSION_${upper} "${${key}}" PARENT_SCOPE)
    endforeach()
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    # Script mode: the base comes from the top-level CMakeLists.txt. A -P
    # run starts with no policies set, so IN_LIST would not parse; the
    # floor is the project's own (jammy's CMake 3.22 is the oldest used).
    cmake_minimum_required(VERSION 3.20)
    get_filename_component(_root "${CMAKE_CURRENT_LIST_DIR}" DIRECTORY)
    file(STRINGS "${_root}/CMakeLists.txt" _line
         REGEX "^[ \t]*VERSION[ \t]+[0-9]+\\.[0-9]+\\.[0-9]+" LIMIT_COUNT 1)
    if(NOT _line MATCHES "VERSION[ \t]+([0-9]+\\.[0-9]+\\.[0-9]+)")
        message(FATAL_ERROR "no VERSION line in ${_root}/CMakeLists.txt")
    endif()
    set(_base "${CMAKE_MATCH_1}")
    if(NOT DEFINED HOBBYCAD_NIGHTLY)
        set(HOBBYCAD_NIGHTLY "$ENV{HOBBYCAD_NIGHTLY}")
    endif()
    hobbycad_version_compute("${_base}" "${HOBBYCAD_NIGHTLY}")

    if(DEFINED FIELD)
        if(NOT FIELD IN_LIST _HOBBYCAD_VERSION_KEYS)
            message(FATAL_ERROR "FIELD '${FIELD}' is not one of: ${_HOBBYCAD_VERSION_KEYS}")
        endif()
        string(TOUPPER "${FIELD}" _upper)
        execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${HOBBYCAD_VERSION_${_upper}}")
    else()
        foreach(_key IN LISTS _HOBBYCAD_VERSION_KEYS)
            string(TOUPPER "${_key}" _upper)
            if(DEFINED OUT)
                file(APPEND "${OUT}" "${_key}=${HOBBYCAD_VERSION_${_upper}}\n")
            else()
                execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${_key}=${HOBBYCAD_VERSION_${_upper}}")
            endif()
        endforeach()
    endif()
else()
    # Configure mode: -DHOBBYCAD_NIGHTLY wins, then the environment. Not a
    # cache entry by default, so a later configure in the same build tree
    # follows the environment it is given rather than a remembered stamp.
    if(NOT DEFINED HOBBYCAD_NIGHTLY)
        set(HOBBYCAD_NIGHTLY "$ENV{HOBBYCAD_NIGHTLY}")
    endif()
    hobbycad_version_compute("${PROJECT_VERSION}" "${HOBBYCAD_NIGHTLY}")
endif()
