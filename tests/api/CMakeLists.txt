# SPDX-License-Identifier: MIT
# API-lane tests. Requires abp_api (src/api). Run: ctest -R '^api_'
find_package(Qt6 REQUIRED COMPONENTS Test)
enable_testing()

foreach(t client models session live extras pending merge catalog audio_sync audio_live realtime cross_format)
    add_executable(tst_api_${t} tst_${t}.cpp)
    set_target_properties(tst_api_${t} PROPERTIES AUTOMOC ON)
    target_link_libraries(tst_api_${t} PRIVATE abp_api Qt6::Test)
    target_compile_definitions(tst_api_${t} PRIVATE
        ABP_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures")
    add_test(NAME api_${t} COMMAND tst_api_${t})
    set_tests_properties(api_${t} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()
