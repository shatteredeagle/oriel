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

# Wi-Fi-only download policy, storage numbers and the downloads model roles: ctest -R '^core_downloads_policy'
add_executable(tst_downloads_policy tst_downloads_policy.cpp)
target_link_libraries(tst_downloads_policy PRIVATE oriel_core oriel_core_host Qt6::Test)
target_include_directories(tst_downloads_policy PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../downloads)
add_test(NAME core_downloads_policy COMMAND tst_downloads_policy)
set_tests_properties(core_downloads_policy PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal" TIMEOUT 120)

# Android core host and token-store contract (desktop, fakes): ctest -R '^core_host'
add_executable(tst_core_host tst_core_host.cpp)
target_link_libraries(tst_core_host PRIVATE oriel_core_host Qt6::Test)
target_include_directories(tst_core_host PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../api ${CMAKE_CURRENT_SOURCE_DIR}/../audio ${CMAKE_CURRENT_SOURCE_DIR}/../downloads)
target_compile_definitions(tst_core_host PRIVATE ABP_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures")
add_test(NAME core_host COMMAND tst_core_host)
set_tests_properties(core_host PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal" TIMEOUT 120)

# Cross-device position sync (socket, pulls, baseline rule, catch-up triggers): ctest -R '^core_sync'
add_executable(tst_core_sync tst_core_sync.cpp)
target_link_libraries(tst_core_sync PRIVATE oriel_core Qt6::Test)
target_include_directories(tst_core_sync PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../api ${CMAKE_CURRENT_SOURCE_DIR}/../audio ${CMAKE_CURRENT_SOURCE_DIR}/../downloads)
target_compile_definitions(tst_core_sync PRIVATE ABP_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures")
add_test(NAME core_sync COMMAND tst_core_sync)
set_tests_properties(core_sync PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal" TIMEOUT 120)

# Live socket test against a real server (skipped unless ABP_LIVE_SERVER / ABP_LIVE_USER / ABP_LIVE_TOKEN_FILE are set).
add_executable(tst_core_sync_live tst_core_sync_live.cpp)
target_link_libraries(tst_core_sync_live PRIVATE oriel_core Qt6::Test)
target_include_directories(tst_core_sync_live PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../api ${CMAKE_CURRENT_SOURCE_DIR}/../audio ${CMAKE_CURRENT_SOURCE_DIR}/../downloads)
add_test(NAME core_sync_live COMMAND tst_core_sync_live)
set_tests_properties(core_sync_live PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal" TIMEOUT 120)

# Cloudflare Access service token: headers on every request family, gateway refusal handling, secret hygiene, and a source scan
# that fails when a request is built around the gate: ctest -R '^core_remote_access'
add_executable(tst_remote_access tst_remote_access.cpp)
target_link_libraries(tst_remote_access PRIVATE oriel_core abp_reader Qt6::Test)
target_include_directories(tst_remote_access PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../api ${CMAKE_CURRENT_SOURCE_DIR}/../audio ${CMAKE_CURRENT_SOURCE_DIR}/../downloads)
target_compile_definitions(tst_remote_access PRIVATE
    ABP_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures"
    ABP_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../src"
    ABP_JAVA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../packaging/android/src")
add_test(NAME core_remote_access COMMAND tst_remote_access)
set_tests_properties(core_remote_access PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal" TIMEOUT 120)

# Continue between listening and reading: which format moved last, silent adoption on the audio side, Undo, the setting.
add_executable(tst_core_continue tst_core_continue.cpp)
target_link_libraries(tst_core_continue PRIVATE oriel_core Qt6::Test)
target_include_directories(tst_core_continue PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../api ${CMAKE_CURRENT_SOURCE_DIR}/../audio ${CMAKE_CURRENT_SOURCE_DIR}/../downloads)
target_compile_definitions(tst_core_continue PRIVATE ABP_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures")
add_test(NAME core_continue COMMAND tst_core_continue)
set_tests_properties(core_continue PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal" TIMEOUT 120)

# Live, opt-in (writes to a real server and puts the rows back): continue between listening and reading against Audiobookshelf + BookBridge.
add_executable(tst_continue_live tst_continue_live.cpp)
target_link_libraries(tst_continue_live PRIVATE oriel_core abp_reader Qt6::Test)
target_include_directories(tst_continue_live PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../api ${CMAKE_CURRENT_SOURCE_DIR}/../audio ${CMAKE_CURRENT_SOURCE_DIR}/../downloads)
add_test(NAME core_continue_live COMMAND tst_continue_live)
set_tests_properties(core_continue_live PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal" TIMEOUT 300)

# Version: valid semver, equal to project(oriel VERSION ...), build id format; and the CMake-side rules (Android versionCode).
add_executable(tst_version tst_version.cpp)
target_link_libraries(tst_version PRIVATE oriel_core Qt6::Test)
target_compile_definitions(tst_version PRIVATE ORIEL_EXPECTED_VERSION_CORE="${PROJECT_VERSION}" ORIEL_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME core_version COMMAND tst_version)
set_tests_properties(core_version PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal" TIMEOUT 60)
add_test(NAME core_version_rules COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/version_rules.cmake")

# Oriel pairing gateway against the real Worker running locally (opt-in: ABP_GATEWAY_DIR=<oriel-gateway checkout>; skipped otherwise):
# ctest -R '^core_gateway_live'
add_executable(tst_gateway_live tst_gateway_live.cpp)
target_link_libraries(tst_gateway_live PRIVATE abp_api Qt6::Test)
target_compile_definitions(tst_gateway_live PRIVATE ABP_GATEWAY_RIG="${CMAKE_CURRENT_SOURCE_DIR}/gateway_live_server.mjs")
add_test(NAME core_gateway_live COMMAND tst_gateway_live)
set_tests_properties(core_gateway_live PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal" TIMEOUT 240 SKIP_RETURN_CODE 77)

# A live test that ran nothing because its ABP_* variables are not set shows as Skipped in ctest, not Passed.
set_tests_properties(core_sync_live core_continue_live PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP *:[^\n]*set ABP_")

# Update check (docs/updates.md): version compare, release JSON, asset choice per platform, SHA256SUMS, URL allow-list, the whole
# check / download / verify / install flow against a fake fetcher, and HttpFetcher's redirect rules against a local server.
add_executable(tst_update tst_update.cpp)
target_link_libraries(tst_update PRIVATE abp_app Qt6::Test)
add_test(NAME core_update COMMAND tst_update)
set_tests_properties(core_update PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal" TIMEOUT 60)
