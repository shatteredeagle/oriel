# SPDX-License-Identifier: MIT
# Reader-lane tests (no server, no display). Run: ctest -R '^reader_'
find_package(Qt6 REQUIRED COMPONENTS Test Quick QuickControls2)
enable_testing()

foreach(t epub layout alignment controller real ui_page ebook ebook_live features tts gap continue modes perf rtl robust async_build)
    add_executable(tst_reader_${t} tst_${t}.cpp)
    set_target_properties(tst_reader_${t} PROPERTIES AUTOMOC ON)
    target_link_libraries(tst_reader_${t} PRIVATE abp_reader Qt6::Test Qt6::Quick Qt6::QuickControls2)
    target_compile_definitions(tst_reader_${t} PRIVATE
        ABP_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures"
        ABP_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../qml")
    add_test(NAME reader_${t} COMMAND tst_reader_${t})
    set_tests_properties(reader_${t} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
endforeach()

# A live test that ran nothing because its ABP_* variables are not set shows as Skipped in ctest, not Passed.
set_tests_properties(reader_ebook_live reader_real PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP *:[^\n]*set ABP_")
