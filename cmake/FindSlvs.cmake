# =====================================================================
#  cmake/FindSlvs.cmake — HobbyCAD's fork of the SolveSpace solver
# =====================================================================
#
#  HobbyCAD needs its own fork of SolveSpace's constraint solver library,
#  never stock libslvs (Aaron, 2026-10-14). The fork's Slvs_System carries
#  fields stock's lacks, so a HobbyCAD built against one header and run
#  against the other library misreads every solve, without any error.
#
#  From 3.3hc the fork is a library of its own, libslvshc: pkg-config module
#  slvshc, header slvshc/slvs.h, SONAME libslvshc.so.1. Before that it is
#  named libslvs (3.2p*), as stock is, so that name is accepted only when
#  its slvs.h says SLVS_IS_HOBBYCAD_BUILD.
#
#  Either way the header must advertise the fork features HobbyCAD needs to
#  stay up: the fault handoff (without it a solver fault aborts HobbyCAD),
#  free-parameter reporting and drag weights.
#
#  The header examined is the first of the found target's include
#  directories that holds slvs.h, otherwise the default search (pkg-config
#  drops system directories such as /usr/include from a module's flags).
#  Slvs::Slvs hands its path to consumers as HOBBYCAD_SLVS_HEADER, so the
#  compiler uses exactly that header whatever its search order.
#
#  Usage:
#      find_package(Slvs [REQUIRED])
#
#  Result:
#      Slvs_FOUND          the fork was found
#      Slvs::Slvs          imported target to link; defines HOBBYCAD_SLVS_HEADER,
#                          the path of the slvs.h to #include
#      Slvs_VERSION        the header's SLVS_VERSION_STRING, e.g. 3.3hc
#      Slvs_HEADER         the slvs.h examined
#      Slvs_HAS_<FEATURE>  TRUE for each SLVS_HAS_<FEATURE> it defines
#      Slvs_FEATURES       those features, as a list
#  and in the cache, for the test suites (tests/hc-flags.sh), which link
#  the same library without CMake:
#      Slvs_LIBRARY_NAME   slvshc, or slvs for a 3.2 fork build
#      Slvs_INCLUDE_DIR    directory holding slvs.h
#      Slvs_LIBRARY        the library file, when known
# =====================================================================

include(FindPackageHandleStandardArgs)
find_package(PkgConfig QUIET)

set(_slvs_required_features FATAL_ERROR_HANDLER FREE_PARAMS DRAG_WEIGHTS)

# Sets _slvs_header to the slvs.h the compiler would see for <target>.
# <subdir> is where the default search looks below each include root.
function(_slvs_header_for target subdir)
    set(_found "")
    get_target_property(_dirs ${target} INTERFACE_INCLUDE_DIRECTORIES)
    foreach(_d IN LISTS _dirs)
        if(EXISTS "${_d}/slvs.h")
            set(_found "${_d}/slvs.h")
            break()
        endif()
    endforeach()
    if(NOT _found)
        find_path(_SLVS_DEFAULT_ROOT "${subdir}slvs.h")
        if(_SLVS_DEFAULT_ROOT)
            set(_found "${_SLVS_DEFAULT_ROOT}/${subdir}slvs.h")
        endif()
        unset(_SLVS_DEFAULT_ROOT CACHE)
    endif()
    set(_slvs_header "${_found}" PARENT_SCOPE)
endfunction()

# Sets _slvs_why to why <header> is refused, empty when it is the fork
# with every required feature.
function(_slvs_judge header)
    if(NOT header)
        set(_slvs_why "no slvs.h could be found for it" PARENT_SCOPE)
        return()
    endif()
    file(STRINGS "${header}" _defs REGEX "^#define[ \t]+SLVS_")
    if(NOT _defs MATCHES "SLVS_IS_HOBBYCAD_BUILD[ \t]+1")
        set(_slvs_why "${header} is stock SolveSpace's, not HobbyCAD's fork" PARENT_SCOPE)
        return()
    endif()
    foreach(_f IN LISTS _slvs_required_features)
        if(NOT _defs MATCHES "SLVS_HAS_${_f}[ \t]+1")
            set(_slvs_why "${header} is a fork build too old for HobbyCAD (no SLVS_HAS_${_f})" PARENT_SCOPE)
            return()
        endif()
    endforeach()
    set(_slvs_why "" PARENT_SCOPE)
endfunction()

set(_slvs_target "")
set(Slvs_REASON "")

# Tries one candidate: <target> for library <name>, header below <subdir>.
macro(_slvs_try target name subdir)
    if(NOT _slvs_target AND TARGET ${target})
        _slvs_header_for(${target} "${subdir}")
        _slvs_judge("${_slvs_header}")
        if(_slvs_why)
            if(NOT Slvs_REASON)
                set(Slvs_REASON "lib${name}: ${_slvs_why}")
            endif()
        else()
            set(_slvs_target ${target})
            set(_slvs_name ${name})
        endif()
    endif()
endmacro()

# 1. libslvshc through pkg-config, then by its header and library.
if(PKG_CONFIG_FOUND)
    pkg_check_modules(SLVSHC QUIET IMPORTED_TARGET slvshc)
    if(SLVSHC_FOUND)
        _slvs_try(PkgConfig::SLVSHC slvshc "")
        if(_slvs_target STREQUAL "PkgConfig::SLVSHC")
            list(GET SLVSHC_LINK_LIBRARIES 0 _slvs_file)
        endif()
    endif()
endif()
if(NOT _slvs_target)
    find_path(_SLVSHC_ROOT slvshc/slvs.h)
    find_library(_SLVSHC_LIB slvshc)
    if(_SLVSHC_ROOT AND _SLVSHC_LIB AND NOT TARGET Slvs::_slvshc)
        add_library(Slvs::_slvshc UNKNOWN IMPORTED)
        set_target_properties(Slvs::_slvshc PROPERTIES
            IMPORTED_LOCATION "${_SLVSHC_LIB}"
            INTERFACE_INCLUDE_DIRECTORIES "${_SLVSHC_ROOT}/slvshc")
    endif()
    _slvs_try(Slvs::_slvshc slvshc "slvshc/")
    if(_slvs_target STREQUAL "Slvs::_slvshc")
        set(_slvs_file "${_SLVSHC_LIB}")
    endif()
endif()

# 2. Until 3.3hc: the fork under the libslvs name, only when its header is
#    the fork's.
if(NOT _slvs_target AND PKG_CONFIG_FOUND)
    foreach(_pc libslvs slvs)
        string(TOUPPER "SLVSPC_${_pc}" _prefix)
        pkg_check_modules(${_prefix} QUIET IMPORTED_TARGET ${_pc})
        if(${_prefix}_FOUND)
            _slvs_try(PkgConfig::${_prefix} slvs "")
            if(_slvs_target STREQUAL "PkgConfig::${_prefix}")
                list(GET ${_prefix}_LINK_LIBRARIES 0 _slvs_file)
                break()
            endif()
        endif()
    endforeach()
endif()
if(NOT _slvs_target)
    find_path(_SLVS_ROOT slvs.h)
    find_library(_SLVS_LIB slvs)
    if(_SLVS_ROOT AND _SLVS_LIB AND NOT TARGET Slvs::_slvs)
        add_library(Slvs::_slvs UNKNOWN IMPORTED)
        set_target_properties(Slvs::_slvs PROPERTIES
            IMPORTED_LOCATION "${_SLVS_LIB}"
            INTERFACE_INCLUDE_DIRECTORIES "${_SLVS_ROOT}")
    endif()
    _slvs_try(Slvs::_slvs slvs "")
    if(_slvs_target STREQUAL "Slvs::_slvs")
        set(_slvs_file "${_SLVS_LIB}")
    endif()
endif()

if(_slvs_target)
    set(Slvs_HEADER "${_slvs_header}")
    set(Slvs_REASON "")
    file(STRINGS "${Slvs_HEADER}" _slvs_defs REGEX "^#define[ \t]+SLVS_")
    string(REGEX MATCH "SLVS_VERSION_STRING[ \t]+\"([^\"]*)\"" _m "${_slvs_defs}")
    set(Slvs_VERSION "${CMAKE_MATCH_1}")
    set(Slvs_FEATURES "")
    foreach(_line IN LISTS _slvs_defs)
        if(_line MATCHES "^#define[ \t]+SLVS_HAS_([A-Z0-9_]+)[ \t]+1")
            set(Slvs_HAS_${CMAKE_MATCH_1} TRUE)
            list(APPEND Slvs_FEATURES ${CMAKE_MATCH_1})
        endif()
    endforeach()
    get_filename_component(_slvs_incdir "${Slvs_HEADER}" DIRECTORY)
    set(Slvs_LIBRARY_NAME "${_slvs_name}" CACHE INTERNAL "solver library HobbyCAD links")
    set(Slvs_INCLUDE_DIR "${_slvs_incdir}" CACHE INTERNAL "directory holding slvs.h")
    set(Slvs_LIBRARY "${_slvs_file}" CACHE INTERNAL "solver library file")
    if(NOT TARGET Slvs::Slvs)
        # Consumers include the header judged above by its path, through
        # HOBBYCAD_SLVS_HEADER, not by <slvs.h>: Apple clang searches
        # /usr/local/include before every -isystem directory (imported
        # targets' include directories are -isystem), so <slvs.h> there
        # finds Homebrew's libslvs ahead of the library chosen here, and the
        # program is compiled against one header and linked to another.
        add_library(Slvs::Slvs INTERFACE IMPORTED)
        set_target_properties(Slvs::Slvs PROPERTIES
            INTERFACE_LINK_LIBRARIES ${_slvs_target}
            INTERFACE_COMPILE_DEFINITIONS "HOBBYCAD_SLVS_HEADER=\"${Slvs_HEADER}\"")
    endif()
elseif(NOT Slvs_REASON)
    set(Slvs_REASON "neither libslvshc nor a fork build of libslvs was found")
endif()

mark_as_advanced(_SLVSHC_ROOT _SLVSHC_LIB _SLVS_ROOT _SLVS_LIB)

string(CONCAT _slvs_message
    "${Slvs_REASON}. HobbyCAD needs its fork of the solver, libslvshc (or, until 3.3hc, the fork's libslvs):\n"
    "  Linux:          sudo add-apt-repository ppa:ayourk/hobbycad && sudo apt install libslvshc-dev\n"
    "  Windows/macOS:  the libslvshc port of the ayourk/hobbycad-vcpkg registry, or brew install ayourk/hobbycad/libslvshc\n"
    "  From source:    https://github.com/ayourk/solvespace")
find_package_handle_standard_args(Slvs
    REQUIRED_VARS Slvs_HEADER
    VERSION_VAR Slvs_VERSION
    REASON_FAILURE_MESSAGE "${_slvs_message}")
unset(_slvs_message)

unset(_slvs_target)
unset(_slvs_name)
unset(_slvs_file)
unset(_slvs_header)
unset(_slvs_why)
unset(_slvs_defs)
