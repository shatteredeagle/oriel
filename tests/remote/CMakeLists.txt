# SPDX-License-Identifier: MIT
# Core IPC contract tests: a real OrielCore + CoreServer and CoreClient proxies over a real local socket, against the mock ABS
# server and the fake audio output. Run: ctest -R '^remote_'
find_package(Qt6 REQUIRED COMPONENTS Test)
set(CMAKE_AUTOMOC ON)

add_executable(tst_remote tst_remote.cpp)
target_link_libraries(tst_remote PRIVATE oriel_remote abp_remote_app Qt6::Test)
target_include_directories(tst_remote PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../api ${CMAKE_CURRENT_SOURCE_DIR}/../audio ${CMAKE_CURRENT_SOURCE_DIR}/../downloads)
target_compile_definitions(tst_remote PRIVATE ABP_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures")
add_test(NAME remote_contract COMMAND tst_remote)
set_tests_properties(remote_contract PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal" TIMEOUT 180)
