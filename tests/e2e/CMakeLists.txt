# SPDX-License-Identifier: MIT
# End-to-end test of the real app wiring (abp::AppContext) against the QTcpServer mock of the server:
# login -> library -> play -> seek -> sync -> bookmark -> close, plus offline playback from downloads.
# Run: ctest -R e2e
find_package(Qt6 REQUIRED COMPONENTS Test Gui)
set(CMAKE_AUTOMOC ON)

add_executable(tst_e2e tst_e2e.cpp)
target_link_libraries(tst_e2e PRIVATE abp_app Qt6::Test Qt6::Gui)
target_include_directories(tst_e2e PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../api ${CMAKE_CURRENT_SOURCE_DIR}/../audio ${CMAKE_CURRENT_SOURCE_DIR}/../downloads)
target_compile_definitions(tst_e2e PRIVATE ABP_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures"
    ABP_EPUB_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures/tiny.epub")
add_test(NAME e2e COMMAND tst_e2e)
set_tests_properties(e2e PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
