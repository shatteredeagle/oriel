# SPDX-License-Identifier: MIT
# The one place the version is derived (docs/releasing.md).
#
#   project(oriel VERSION X.Y.Z)      the single source of truth for the numbers (CMakeLists.txt)
#   ORIEL_PRERELEASE                  optional suffix without the dash, e.g. "beta.1" -> 0.3.0-beta.1
#   -DABP_VERSION=<semver>            overrides everything (release scripts pass the tag's version)
#
# Outputs (variables in the including scope):
#   ORIEL_VERSION_CORE    X.Y.Z                       numeric only: macOS bundle version, Windows resource
#   ORIEL_VERSION         X.Y.Z[-pre]                 semver without build metadata (what ABP_VERSION compiles to)
#   ORIEL_BUILD_ID        "" or "<shortgit>[-dirty]"  build metadata; empty for release builds and when git is absent
#   ORIEL_VERSION_FULL    ORIEL_VERSION[+ORIEL_BUILD_ID]
#   ORIEL_VERSION_CODE    Android versionCode: major*10000 + minor*100 + patch
#
# Release build = -DORIEL_RELEASE=ON, or HEAD exactly at a tag v*. Everything else is a dev build and carries the git hash.

set(ORIEL_SEMVER_REGEX "^([0-9]+)\\.([0-9]+)\\.([0-9]+)(-[0-9A-Za-z.-]+)?(\\+[0-9A-Za-z.-]+)?$")

# oriel_version_parts(<semver> <core_out> <code_out>): X.Y.Z and the Android versionCode of any semver string.
function(oriel_version_parts ver core_out code_out)
    if(NOT ver MATCHES "${ORIEL_SEMVER_REGEX}")
        message(FATAL_ERROR "'${ver}' is not a semantic version (X.Y.Z[-pre][+build])")
    endif()
    set(maj ${CMAKE_MATCH_1})
    set(min ${CMAKE_MATCH_2})
    set(pat ${CMAKE_MATCH_3})
    if(min GREATER 99 OR pat GREATER 99 OR maj GREATER 210000)
        message(FATAL_ERROR "'${ver}': minor and patch must be below 100 for the Android versionCode rule")
    endif()
    math(EXPR code "${maj} * 10000 + ${min} * 100 + ${pat}")
    set(${core_out} "${maj}.${min}.${pat}" PARENT_SCOPE)
    set(${code_out} "${code}" PARENT_SCOPE)
endfunction()

# A macro, not a function: sets the outputs listed above. Call after project().
macro(oriel_resolve_version)
    set(ORIEL_PRERELEASE "" CACHE STRING "Pre-release suffix without the dash, for example beta.1")
    option(ORIEL_RELEASE "Release build: no git build metadata in the version" OFF)
    set(ABP_VERSION "" CACHE STRING "Override the version string (release scripts pass the tag's version)")

    if(ABP_VERSION)
        string(REGEX REPLACE "^v" "" _ov "${ABP_VERSION}")
        string(REGEX REPLACE "\\+.*$" "" ORIEL_VERSION "${_ov}")
    elseif(ORIEL_PRERELEASE)
        set(ORIEL_VERSION "${PROJECT_VERSION}-${ORIEL_PRERELEASE}")
    else()
        set(ORIEL_VERSION "${PROJECT_VERSION}")
    endif()
    oriel_version_parts("${ORIEL_VERSION}" ORIEL_VERSION_CORE ORIEL_VERSION_CODE)

    set(ORIEL_BUILD_ID "")
    if(NOT ORIEL_RELEASE)
        find_package(Git QUIET)
        if(GIT_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")   # a directory, or a file in a worktree
            execute_process(COMMAND "${GIT_EXECUTABLE}" describe --exact-match --tags --match "v[0-9]*" HEAD
                WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" OUTPUT_QUIET ERROR_QUIET RESULT_VARIABLE _tag_rc)
            execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse --short=7 HEAD
                WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" OUTPUT_VARIABLE _hash ERROR_QUIET
                RESULT_VARIABLE _hash_rc OUTPUT_STRIP_TRAILING_WHITESPACE)
            execute_process(COMMAND "${GIT_EXECUTABLE}" diff-index --quiet HEAD --
                WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" ERROR_QUIET RESULT_VARIABLE _dirty_rc)
            if(NOT _tag_rc EQUAL 0 AND _hash_rc EQUAL 0 AND _hash)
                set(ORIEL_BUILD_ID "${_hash}")
                if(NOT _dirty_rc EQUAL 0)
                    string(APPEND ORIEL_BUILD_ID "-dirty")
                endif()
            endif()
        endif()
    endif()
    if(ORIEL_BUILD_ID)
        set(ORIEL_VERSION_FULL "${ORIEL_VERSION}+${ORIEL_BUILD_ID}")
    else()
        set(ORIEL_VERSION_FULL "${ORIEL_VERSION}")
    endif()
    set(ABP_VERSION "${ORIEL_VERSION}")   # a normal variable shadows the cache entry for the rest of the configure
    message(STATUS "oriel ${ORIEL_VERSION_FULL} (Android versionCode ${ORIEL_VERSION_CODE})")
endmacro()
