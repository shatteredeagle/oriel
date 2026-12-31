# SPDX-License-Identifier: MIT
# Cast tests: the codec, the session against a fake TLS receiver (fake_cast_receiver.h), and the output with PlayerController.
# Nothing here talks to a real device or to the network beyond 127.0.0.1.
find_package(Qt6 REQUIRED COMPONENTS Test Network)
set(CMAKE_AUTOMOC ON)

function(abp_cast_test name)
    add_executable(${name} ${name}.cpp fake_cast_receiver.h)
    target_link_libraries(${name} PRIVATE abp_cast abp_audio Qt6::Test Qt6::Network)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../audio)
    target_compile_definitions(${name} PRIVATE ABP_CAST_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120 SKIP_RETURN_CODE 77)
endfunction()

abp_cast_test(tst_cast_codec)
abp_cast_test(tst_cast_session)
#abp_cast_test(tst_cast_player)
