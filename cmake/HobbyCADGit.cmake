# =====================================================================
#  cmake/HobbyCADGit.cmake — The git commit this build is from
# =====================================================================
#
#  For About and the update check: a nightly is compared by its commit
#  and the date it was built. Sets, at configure time:
#
#      HOBBYCAD_GIT_COMMIT_VALUE   the full hash, or "unknown"
#      HOBBYCAD_GIT_DATE_VALUE     the commit's date (ISO 8601, committer
#                                  date), or "unknown"
#      HOBBYCAD_GIT_DIRTY_VALUE    1 when tracked files differ from that
#                                  commit, else 0
#
#  "unknown" whenever this source tree is not the top of a git checkout
#  of HobbyCAD: a Debian source package or tarball build, git missing, a
#  repository git refuses (safe.directory), or a packaging repository that
#  keeps the sources below its own top level. It never fails the build.
#  -DHOBBYCAD_GIT_COMMIT=... (with -DHOBBYCAD_GIT_DATE=...) wins, for a
#  packager who knows the commit.
#
#  A new commit or checkout reconfigures (HEAD, the branch's ref and
#  packed-refs are configure dependencies), so the hash follows.
#
#  Part of HobbyCAD.
#  SPDX-License-Identifier: GPL-3.0-only
#
# =====================================================================

set(_hobbycad_commit unknown)
set(_hobbycad_date unknown)
set(_hobbycad_dirty 0)
if(DEFINED HOBBYCAD_GIT_COMMIT AND NOT HOBBYCAD_GIT_COMMIT STREQUAL "")
    set(_hobbycad_commit "${HOBBYCAD_GIT_COMMIT}")
    if(DEFINED HOBBYCAD_GIT_DATE)
        set(_hobbycad_date "${HOBBYCAD_GIT_DATE}")
    endif()
else()
    find_package(Git QUIET)
    if(GIT_FOUND)
        set(_git "${GIT_EXECUTABLE}" -C "${CMAKE_SOURCE_DIR}")
        execute_process(COMMAND ${_git} rev-parse --show-toplevel
                        OUTPUT_VARIABLE _top RESULT_VARIABLE _rc
                        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(_rc EQUAL 0)
            get_filename_component(_top "${_top}" REALPATH)
            get_filename_component(_here "${CMAKE_SOURCE_DIR}" REALPATH)
        endif()
        if(_rc EQUAL 0 AND _top STREQUAL _here)
            execute_process(COMMAND ${_git} log -1 --format=%H%n%cI
                            OUTPUT_VARIABLE _log RESULT_VARIABLE _rc
                            OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
            if(_rc EQUAL 0 AND _log MATCHES "^([0-9a-f]+)\n(.+)$")
                set(_hobbycad_commit "${CMAKE_MATCH_1}")
                set(_hobbycad_date "${CMAKE_MATCH_2}")
                execute_process(COMMAND ${_git} status --porcelain --untracked-files=no
                                OUTPUT_VARIABLE _status RESULT_VARIABLE _rc ERROR_QUIET)
                if(_rc EQUAL 0 AND NOT _status STREQUAL "")
                    set(_hobbycad_dirty 1)
                endif()
                # Reconfigure when HEAD moves: HEAD itself, the branch's
                # loose ref, and packed-refs.
                set(_deps)
                execute_process(COMMAND ${_git} rev-parse --git-path HEAD
                                OUTPUT_VARIABLE _p OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
                list(APPEND _deps "${_p}")
                execute_process(COMMAND ${_git} symbolic-ref -q HEAD
                                OUTPUT_VARIABLE _ref RESULT_VARIABLE _rc
                                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
                if(_rc EQUAL 0)
                    execute_process(COMMAND ${_git} rev-parse --git-path "${_ref}"
                                    OUTPUT_VARIABLE _p OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
                    list(APPEND _deps "${_p}")
                endif()
                execute_process(COMMAND ${_git} rev-parse --git-path packed-refs
                                OUTPUT_VARIABLE _p OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
                list(APPEND _deps "${_p}")
                foreach(_d IN LISTS _deps)
                    if(NOT IS_ABSOLUTE "${_d}")
                        set(_d "${CMAKE_SOURCE_DIR}/${_d}")
                    endif()
                    if(EXISTS "${_d}")
                        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_d}")
                    endif()
                endforeach()
            endif()
        endif()
    endif()
endif()
set(HOBBYCAD_GIT_COMMIT_VALUE "${_hobbycad_commit}")
set(HOBBYCAD_GIT_DATE_VALUE "${_hobbycad_date}")
set(HOBBYCAD_GIT_DIRTY_VALUE "${_hobbycad_dirty}")
message(STATUS "HobbyCAD commit: ${_hobbycad_commit} (${_hobbycad_date}, modified: ${_hobbycad_dirty})")
