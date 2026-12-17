# SPDX-License-Identifier: MIT
# QA lane: adversarial tests. Each failing case documents a confirmed bug (see the comment above it).
# Run: ctest -R '^qa_'. Included from the top-level build when tests/qa exists (see CMakeLists.txt).
find_package(Qt6 REQUIRED COMPONENTS Test Network)
set(CMAKE_AUTOMOC ON)

add_executable(tst_qa_net tst_net.cpp)
target_link_libraries(tst_qa_net PRIVATE abp_api Qt6::Test Qt6::Network)
target_include_directories(tst_qa_net PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../api)
target_compile_definitions(tst_qa_net PRIVATE ABP_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures")
add_test(NAME qa_net COMMAND tst_qa_net)
set_tests_properties(qa_net PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

if(TARGET abp_audio)
    add_executable(tst_qa_player tst_player.cpp)
    target_link_libraries(tst_qa_player PRIVATE abp_audio Qt6::Test Qt6::Gui)
    target_include_directories(tst_qa_player PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../audio)
    add_test(NAME qa_player COMMAND tst_qa_player)
    set_tests_properties(qa_player PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
endif()

if(TARGET abp_downloads)
    add_executable(tst_qa_downloads tst_downloads.cpp)
    target_link_libraries(tst_qa_downloads PRIVATE abp_downloads Qt6::Test Qt6::Network)
    add_test(NAME qa_downloads COMMAND tst_qa_downloads)
    set_tests_properties(qa_downloads PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
endif()
