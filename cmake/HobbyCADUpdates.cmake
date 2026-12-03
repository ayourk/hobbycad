# =====================================================================
#  cmake/HobbyCADUpdates.cmake — Where the update check looks
# =====================================================================
#
#  The one place that names the release feed. The update check (Help >
#  Check for Updates, Preferences > Updates, the `update` command) reads
#  this feed to learn which releases exist and compares them with this
#  build; it downloads and installs nothing. A fork, a packager or a move
#  to another host changes these values and nothing else:
#
#      HOBBYCAD_UPDATE_FEED_URL     the release list the check reads
#      HOBBYCAD_UPDATE_PAGE_URL     where "All releases" opens
#      HOBBYCAD_UPDATE_FEED_FORMAT  how the feed is written:
#                                     github  a JSON array of releases as
#                                             GitHub's REST API lists them
#      HOBBYCAD_UPDATE_CHECK        AUTO (default): built when libcurl is
#                                   found; ON: libcurl required; OFF: no
#                                   update check in this build. Also read
#                                   from the environment, the way CI sets
#                                   it (ON) so that every packaging tool's
#                                   own CMake run sees it, as with
#                                   HOBBYCAD_NIGHTLY
#
#  The default feed is a static file, releases.json, attached to the
#  permanent "updates" release. CI rewrites it after publishing a release
#  or a nightly (scripts/ci/publish-update-feed.sh, which reads the tag and
#  file name from HOBBYCAD_UPDATE_FEED_URL below), keeping the newest
#  release, pre-release and nightly in GitHub's own schema. A static file
#  is served without GitHub's API rate limit (60 requests an hour per
#  address) and can move to any web server. The same format is also what
#  GitHub's API serves at api.github.com/repos/<owner>/<repo>/releases,
#  and what Gitea and Forgejo serve at /api/v1/repos/<owner>/<repo>/releases,
#  so either works as the feed URL as well.
#
#  Each is a cache variable, so -D<name>=<value> at configure time
#  overrides it. An empty feed URL turns the check off as well. The values
#  reach the program through src/libhobbycad/version_info.h.in
#  (hobbycad::updates::Feed::defaultFeed()).
#
#  Script mode, for CI: cmake [-DFIELD=feed_url|page_url|feed_format]
#  -P cmake/HobbyCADUpdates.cmake prints that value (all of them, one
#  NAME=value per line, without FIELD).
#
#  Part of HobbyCAD.
#  SPDX-License-Identifier: GPL-3.0-only
#
# =====================================================================

set(_hobbycad_feed_url "https://github.com/ayourk/hobbycad/releases/download/updates/releases.json")
set(_hobbycad_page_url "https://github.com/ayourk/hobbycad/releases")
set(_hobbycad_feed_format "github")

if(CMAKE_SCRIPT_MODE_FILE)
    cmake_policy(SET CMP0057 NEW)   # IN_LIST; -P runs without the project's policies
    set(_fields feed_url page_url feed_format)
    if(DEFINED FIELD)
        if(NOT FIELD IN_LIST _fields)
            message(FATAL_ERROR "FIELD must be one of: ${_fields}")
        endif()
        execute_process(COMMAND ${CMAKE_COMMAND} -E echo "${_hobbycad_${FIELD}}")
    else()
        foreach(_f IN LISTS _fields)
            execute_process(COMMAND ${CMAKE_COMMAND} -E echo "${_f}=${_hobbycad_${_f}}")
        endforeach()
    endif()
    return()
endif()

set(HOBBYCAD_UPDATE_FEED_URL "${_hobbycad_feed_url}"
    CACHE STRING "Release list the update check reads")
set(HOBBYCAD_UPDATE_PAGE_URL "${_hobbycad_page_url}"
    CACHE STRING "Page the update check opens for all releases")
set(HOBBYCAD_UPDATE_FEED_FORMAT "${_hobbycad_feed_format}"
    CACHE STRING "Release feed format: github")
set_property(CACHE HOBBYCAD_UPDATE_FEED_FORMAT PROPERTY STRINGS github)
if(DEFINED ENV{HOBBYCAD_UPDATE_CHECK} AND NOT "$ENV{HOBBYCAD_UPDATE_CHECK}" STREQUAL "")
    set(_hobbycad_update_check "$ENV{HOBBYCAD_UPDATE_CHECK}")
else()
    set(_hobbycad_update_check "AUTO")
endif()
set(HOBBYCAD_UPDATE_CHECK "${_hobbycad_update_check}"
    CACHE STRING "Build the update check: AUTO (when libcurl is found), ON or OFF")
set_property(CACHE HOBBYCAD_UPDATE_CHECK PROPERTY STRINGS AUTO ON OFF)

if(NOT HOBBYCAD_UPDATE_CHECK MATCHES "^(AUTO|ON|OFF)$")
    message(FATAL_ERROR
        "HOBBYCAD_UPDATE_CHECK '${HOBBYCAD_UPDATE_CHECK}' must be AUTO, ON or OFF.")
endif()
if(NOT HOBBYCAD_UPDATE_FEED_FORMAT STREQUAL "github")
    message(FATAL_ERROR
        "HOBBYCAD_UPDATE_FEED_FORMAT '${HOBBYCAD_UPDATE_FEED_FORMAT}' is not "
        "a format the update check reads (github).")
endif()
message(STATUS "Update feed: ${HOBBYCAD_UPDATE_FEED_URL}")
