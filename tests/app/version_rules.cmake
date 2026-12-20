# SPDX-License-Identifier: MIT
# Run with: cmake -P tests/app/version_rules.cmake   (ctest -R core_version_rules)
# The Android versionCode rule and the semver handling of cmake/OrielVersion.cmake (docs/releasing.md).
get_filename_component(_root "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
include("${_root}/cmake/OrielVersion.cmake")

function(expect ver want_core want_code)
    oriel_version_parts("${ver}" core code)
    if(NOT core STREQUAL want_core OR NOT code STREQUAL want_code)
        message(FATAL_ERROR "${ver}: got core=${core} code=${code}, want ${want_core} / ${want_code}")
    endif()
endfunction()

expect("0.2.0" "0.2.0" "200")
expect("0.2.1" "0.2.1" "201")
expect("0.10.3" "0.10.3" "1003")
expect("1.0.0" "1.0.0" "10000")
expect("1.2.3" "1.2.3" "10203")
expect("0.3.0-beta.1" "0.3.0" "300")        # a pre-release has its release's code (Play never sees it)
expect("0.3.0+a1b2c3d-dirty" "0.3.0" "300")
expect("2.0.0-rc.1+build.5" "2.0.0" "20000")

# the CMake project version must itself be a valid semver core, and ctest's version check compiles it in
file(READ "${_root}/CMakeLists.txt" _top)
if(NOT _top MATCHES "project\\(oriel VERSION ([0-9]+\\.[0-9]+\\.[0-9]+) ")
    message(FATAL_ERROR "project(oriel VERSION X.Y.Z) not found in CMakeLists.txt")
endif()

# what must be rejected
foreach(bad "1.2" "v1.2.3" "1.2.3.4" "1.2.x" "" "1.2.3-" "0.100.0")
    execute_process(COMMAND "${CMAKE_COMMAND}" "-DV=${bad}" "-DR=${_root}" -P "${CMAKE_CURRENT_LIST_DIR}/version_reject.cmake"
        RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
    if(rc EQUAL 0)
        message(FATAL_ERROR "'${bad}' should have been rejected")
    endif()
endforeach()
message(STATUS "version rules ok")
