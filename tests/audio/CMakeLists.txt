# SPDX-License-Identifier: MIT
# Audio lane tests. Included from the top-level build (needs abp_audio) or
# standalone via tests/audio/standalone/CMakeLists.txt.
find_package(Qt6 REQUIRED COMPONENTS Test Gui)
set(CMAKE_AUTOMOC ON)

set(ABP_AUDIO_TEST_ENV "QT_QPA_PLATFORM=offscreen")
if(APPLE)
    # Qt's AVFoundation backend never loads media under the offscreen platform (no
    # CFRunLoop dispatcher); tst_qtoutput needs the real cocoa platform (a logged-in
    # session or ssh into one is enough, no window is shown).
    set(ABP_AUDIO_TEST_ENV "QT_QPA_PLATFORM=cocoa")
endif()

function(abp_audio_test name)
    add_executable(${name} ${name}.cpp fakes.h mediafixture.h)
    target_link_libraries(${name} PRIVATE abp_audio Qt6::Test Qt6::Gui)
    target_compile_definitions(${name} PRIVATE
        ABP_TEST_MEDIA_DIR="${CMAKE_CURRENT_BINARY_DIR}/media")
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "${ABP_AUDIO_TEST_ENV}" TIMEOUT 90 SKIP_RETURN_CODE 77)
endfunction()

abp_audio_test(tst_player)
abp_audio_test(tst_qtoutput)
abp_audio_test(tst_qtvolume)
abp_audio_test(tst_eq)   # the EQ model and RBJ maths: no audio device needed
if(TARGET Qt6::DBus AND TARGET abp_audio)
    get_target_property(_libs abp_audio INTERFACE_LINK_LIBRARIES)
    if(_libs MATCHES "DBus")
        abp_audio_test(tst_mpris)
    endif()
endif()

if(APPLE)
    abp_audio_test(tst_avplayeroutput)   # the iOS audio engine, run against real AVFoundation on the Mac
    enable_language(OBJCXX)
    add_executable(tst_macmediasession tst_macmediasession.mm)
    target_link_libraries(tst_macmediasession PRIVATE abp_audio Qt6::Test Qt6::Gui "-framework MediaPlayer")
    add_test(NAME tst_macmediasession COMMAND tst_macmediasession)
    set_tests_properties(tst_macmediasession PROPERTIES ENVIRONMENT "${ABP_AUDIO_TEST_ENV}" TIMEOUT 60)
endif()
