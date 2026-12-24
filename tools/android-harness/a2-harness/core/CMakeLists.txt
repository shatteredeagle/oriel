# SPDX-License-Identifier: MIT
# THROWAWAY A2 harness (S2): the headless core host in a service process with a Java-only launcher (no Qt Activity), to
# verify on a device: core ready, cold start, memory, kill/restart, token store. Not shipped. See README.md.
# Audio output and media session are stubs here (the real ones are S1's Media3 classes); the token store is the real
# Keystore-backed one. Java sources of org.oriel.core are copied from packaging/android/src at configure time.
cmake_minimum_required(VERSION 3.21)
project(oriel_a2core LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Network Multimedia)
qt_standard_project_setup(REQUIRES 6.5)
set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/../../../../src)
add_subdirectory(${SRC}/api api)
add_subdirectory(${SRC}/audio audio)
add_subdirectory(${SRC}/downloads downloads)
add_subdirectory(${SRC}/app app)

# Stage the package source dir: this harness's manifest/gradle/Java plus the real org.oriel.core sources.
set(STAGE ${CMAKE_CURRENT_BINARY_DIR}/packaging)
file(REMOVE_RECURSE ${STAGE})
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/packaging/ DESTINATION ${STAGE})
file(GLOB CORE_JAVA ${CMAKE_CURRENT_SOURCE_DIR}/../../../../packaging/android/src/org/oriel/core/*.java)
file(COPY ${CORE_JAVA} DESTINATION ${STAGE}/src/org/oriel/core)

qt_add_executable(oriel_a2core main.cpp)
target_link_libraries(oriel_a2core PRIVATE oriel_core_host Qt6::Core)
set_target_properties(oriel_a2core PROPERTIES
    QT_ANDROID_PACKAGE_SOURCE_DIR ${STAGE}
    QT_ANDROID_PACKAGE_NAME org.oriel.a2core
    QT_ANDROID_MIN_SDK_VERSION 28
    QT_ANDROID_TARGET_SDK_VERSION 36)
option(A2_REAL_AUDIO "Link S1's Media3 factories instead of the stubs (needs S1's sources in abp_audio)" OFF)
if(NOT A2_REAL_AUDIO)
    target_sources(oriel_a2core PRIVATE stubs.cpp)
endif()
