# SPDX-License-Identifier: MIT
# OrielCore tests: the UI-free core built on a plain QCoreApplication (QTEST_GUILESS_MAIN), no Quick, no QML.
# Run: ctest -R '^core_'
find_package(Qt6 REQUIRED COMPONENTS Test)
set(CMAKE_AUTOMOC ON)

add_executable(tst_core tst_core.cpp)
target_link_libraries(tst_core PRIVATE oriel_core Qt6::Test)
target_include_directories(tst_core PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../api ${CMAKE_CURRENT_SOURCE_DIR}/../audio ${CMAKE_CURRENT_SOURCE_DIR}/../downloads)
target_compile_definitions(tst_core PRIVATE ABP_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures")
add_test(NAME core_headless COMMAND tst_core)
# "minimal" is the Qt platform with no windowing system at all; the test also checks that no QGuiApplication exists.
set_tests_properties(core_headless PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal" TIMEOUT 120)
