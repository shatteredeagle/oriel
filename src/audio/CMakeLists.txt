# SPDX-License-Identifier: MIT
# abp_audio: playback engine (static lib).
#   find_package(Qt6 REQUIRED COMPONENTS Core Multimedia) is done here, so the
#   parent only needs CMAKE_AUTOMOC (set below for this directory).
# Requires the shared value types in src/api/types.h. If the api lane's target
# `abp_api` exists it must be added BEFORE this directory (it owns moc for
# types.h); otherwise a private stand-in library is built so this lane builds alone.
cmake_minimum_required(VERSION 3.21)

find_package(Qt6 REQUIRED COMPONENTS Core Multimedia)
find_package(Qt6 QUIET OPTIONAL_COMPONENTS DBus)

set(CMAKE_AUTOMOC ON)

add_library(abp_audio STATIC
    audiooutput.h
    qtaudiooutput.h qtaudiooutput.cpp
    playercontroller.h playercontroller.cpp
    platform/mediasession.h
    platform/mediasessionbridge.h platform/mediasessionbridge.cpp
    platform/mediasession_factory.cpp
)
target_compile_features(abp_audio PUBLIC cxx_std_17)
target_include_directories(abp_audio PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>)
target_link_libraries(abp_audio PUBLIC Qt6::Core Qt6::Multimedia)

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
if(APPLE AND NOT IOS)
    find_package(Qt6 REQUIRED COMPONENTS Network)
    enable_language(OBJCXX)
    target_sources(abp_audio PRIVATE platform/mac/mediasession_mac.h platform/mac/mediasession_mac.mm)
    target_link_libraries(abp_audio PUBLIC Qt6::Network "-framework MediaPlayer" "-framework AppKit")
    target_compile_definitions(abp_audio PUBLIC ABP_HAVE_MAC_MEDIASESSION)
endif()
# Windows: SystemMediaTransportControls via C++/WinRT (headers ship with the Windows SDK).
# MSVC only: MinGW has no usable C++/WinRT.
if(WIN32 AND MSVC)
    target_sources(abp_audio PRIVATE platform/win/smtc.h platform/win/smtc.cpp)
    target_link_libraries(abp_audio PUBLIC WindowsApp)
    target_compile_definitions(abp_audio PUBLIC ABP_HAVE_SMTC)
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
        add_test(NAME tst_android_java_logic
            COMMAND ${CMAKE_COMMAND} -E env JAVA_HOME=${Java_JAVA_HOME} PATH=$ENV{PATH}
                    sh ${CMAKE_SOURCE_DIR}/packaging/android/test/run.sh ${CMAKE_CURRENT_BINARY_DIR}/android-java-test)
        set_tests_properties(tst_android_java_logic PROPERTIES TIMEOUT 120 PASS_REGULAR_EXPRESSION "ALL PASSED")
    else()
        message(STATUS "No JDK with javac: tst_android_java_logic skipped")
    endif()
endif()
