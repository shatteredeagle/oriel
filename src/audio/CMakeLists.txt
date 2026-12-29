# SPDX-License-Identifier: MIT
# abp_audio: playback engine (static lib).
#   find_package(Qt6 REQUIRED COMPONENTS Core Multimedia) is done here, so the
#   parent only needs CMAKE_AUTOMOC (set below for this directory).
# Requires the shared value types in src/api/types.h. If the api lane's target
# `abp_api` exists it must be added BEFORE this directory (it owns moc for
# types.h); otherwise a private stand-in library is built so this lane builds alone.
cmake_minimum_required(VERSION 3.21)

if(IOS)
    # iOS plays through AVPlayer (platform/ios/avplayeroutput.mm): Qt's iOS kit only has the FFmpeg media plugin, which we do
    # not want in the app (docs/ios/PLAN.md 3.2). Qt Multimedia is not linked at all.
    find_package(Qt6 REQUIRED COMPONENTS Core Gui)
else()
    find_package(Qt6 REQUIRED COMPONENTS Core Multimedia)
endif()
find_package(Qt6 QUIET OPTIONAL_COMPONENTS DBus)

set(CMAKE_AUTOMOC ON)

# The EQ model and RBJ maths: Qt Core only, so every target (and the unit tests) can use it.
add_library(abp_eq STATIC eq/eqprofile.h eq/eqprofile.cpp)
target_compile_features(abp_eq PUBLIC cxx_std_17)
target_include_directories(abp_eq PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>)
target_link_libraries(abp_eq PUBLIC Qt6::Core)

add_library(abp_audio STATIC
    audiooutput.h
    playercontroller.h playercontroller.cpp
    platform/mediasession.h
    platform/mediasessionbridge.h platform/mediasessionbridge.cpp
    platform/mediasession_factory.cpp
)
target_compile_features(abp_audio PUBLIC cxx_std_17)
target_include_directories(abp_audio PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>)
target_link_libraries(abp_audio PUBLIC Qt6::Core abp_eq)
if(IOS)
    target_compile_definitions(abp_audio PUBLIC ABP_NO_QT_MULTIMEDIA=1)
else()
    target_sources(abp_audio PRIVATE qtaudiooutput.h qtaudiooutput.cpp)
    target_link_libraries(abp_audio PUBLIC Qt6::Multimedia)
endif()

if(TARGET abp_api)
    target_link_libraries(abp_audio PUBLIC abp_api)
elseif(NOT TARGET abp_types)
    # types.h declares a QObject (IPlaybackBackend): something must run moc on it.
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/abp_types_stub.cpp "#include \"api/types.h\"\n")
    add_library(abp_types STATIC ${CMAKE_CURRENT_BINARY_DIR}/abp_types_stub.cpp ../api/types.h)
    target_include_directories(abp_types PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
    target_link_libraries(abp_types PUBLIC Qt6::Core)
    target_link_libraries(abp_audio PUBLIC abp_types)
endif()

if(UNIX AND NOT APPLE AND TARGET Qt6::DBus)
    target_sources(abp_audio PRIVATE platform/mpris.h platform/mpris.cpp)
    target_link_libraries(abp_audio PUBLIC Qt6::DBus)
    target_compile_definitions(abp_audio PUBLIC ABP_HAVE_MPRIS)
endif()
if(APPLE)
    find_package(Qt6 REQUIRED COMPONENTS Network Gui)   # Gui: QImage for the Now Playing artwork
    enable_language(OBJCXX)
    target_sources(abp_audio PRIVATE platform/mac/mediasession_mac.h platform/mac/mediasession_mac.mm)
    target_link_libraries(abp_audio PUBLIC Qt6::Network Qt6::Gui "-framework MediaPlayer")
    target_compile_definitions(abp_audio PUBLIC ABP_HAVE_MAC_MEDIASESSION)
    # AVPlayer output and AVAudioSession (iOS app; also built on macOS so tests/audio can exercise AvPlayerAudioOutput).
    target_sources(abp_audio PRIVATE
        platform/ios/avplayeroutput.h platform/ios/avplayeroutput.mm
        platform/ios/audiosession_ios.h platform/ios/audiosession_ios.mm)
    target_link_libraries(abp_audio PUBLIC "-framework AVFoundation" "-framework CoreMedia" "-framework Foundation")
    target_compile_definitions(abp_audio PUBLIC ABP_HAVE_AVPLAYER_OUTPUT)
    set_source_files_properties(platform/ios/avplayeroutput.mm platform/ios/audiosession_ios.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    if(IOS)
        target_link_libraries(abp_audio PUBLIC "-framework UIKit")
        set_source_files_properties(platform/mac/mediasession_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")   # UIImage artwork
    else()
        target_link_libraries(abp_audio PUBLIC "-framework AppKit")
    endif()
endif()
# Windows: SystemMediaTransportControls via C++/WinRT (headers ship with the Windows SDK).
# MSVC only: MinGW has no usable C++/WinRT.
if(WIN32 AND MSVC)
    target_sources(abp_audio PRIVATE platform/win/smtc.h platform/win/smtc.cpp)
    target_link_libraries(abp_audio PUBLIC WindowsApp)
    target_compile_definitions(abp_audio PUBLIC ABP_HAVE_SMTC)
    # C++/WinRT with the current MSVC STL wants <coroutine> (C++20); <experimental/coroutine> is a hard error there.
    set_source_files_properties(platform/win/smtc.cpp PROPERTIES COMPILE_OPTIONS "/std:c++20")
endif()
# Android: ExoPlayer in the Media3 playback service (Java in packaging/android), reached through JNI.
# Replaces QtAudioOutput and the OS session of the desktop builds; see docs/mobile/android-design.md section 5.
if(ANDROID)
    target_sources(abp_audio PRIVATE
        platform/android/platform_android.h
        platform/android/jni_bridge.h platform/android/jni_bridge.cpp
        platform/android/media3output.h platform/android/media3output.cpp
        platform/android/mediasession_android.h platform/android/mediasession_android.cpp)
    target_compile_definitions(abp_audio PUBLIC ABP_HAVE_ANDROID_AUDIO)
endif()

# Pure-Java logic of the Android side (chapter timeline, token-to-header split) runs on a desktop JDK.
if(NOT ANDROID AND ABP_BUILD_TESTS)
    find_package(Java COMPONENTS Development QUIET)
    if(Java_FOUND)
        # Judged by the exit code and by a completion line from every suite (android_java_logic.cmake), not by one "ALL PASSED":
        # PASS_REGULAR_EXPRESSION would make ctest ignore the exit code. The JDK is the one FindJava found, not whatever PATH had.
        get_filename_component(_javac_dir "${Java_JAVAC_EXECUTABLE}" DIRECTORY)
        add_test(NAME tst_android_java_logic
            COMMAND ${CMAKE_COMMAND} -DRUN_SH=${CMAKE_SOURCE_DIR}/packaging/android/test/run.sh
                    -DOUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/android-java-test -DJAVAC_DIR=${_javac_dir}
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/android_java_logic.cmake)
        set_tests_properties(tst_android_java_logic PROPERTIES TIMEOUT 120 SKIP_REGULAR_EXPRESSION "ORIEL-SKIP")
    else()
        message(STATUS "No JDK with javac: tst_android_java_logic skipped")
    endif()
endif()
