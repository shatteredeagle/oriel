# SPDX-License-Identifier: MIT
# Downloads-lane tests. Requires abp_downloads (src/downloads). Run: ctest -R '^downloads_'
find_package(Qt6 REQUIRED COMPONENTS Test)
enable_testing()

foreach(t manager live)
    add_executable(tst_downloads_${t} tst_${t}.cpp)
    set_target_properties(tst_downloads_${t} PROPERTIES AUTOMOC ON)
    target_link_libraries(tst_downloads_${t} PRIVATE abp_downloads Qt6::Test)
    add_test(NAME downloads_${t} COMMAND tst_downloads_${t})
    set_tests_properties(downloads_${t} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# A live test that ran nothing because its ABP_* variables are not set shows as Skipped in ctest, not Passed.
set_tests_properties(downloads_live PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP *:[^\n]*set ABP_")
