# SPDX-License-Identifier: MIT
# THROWAWAY A2 harness (S1): a headless Qt service that wires PlayerController + Media3AudioOutput +
# AndroidMediaSession exactly as OrielCore will, against a fake backend, so the Media3 side can be
# verified on a device without the rest of A2. Not shipped. See README.md.
cmake_minimum_required(VERSION 3.21)
project(oriel_a2_harness LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Network Multimedia)
qt_standard_project_setup(REQUIRES 6.5)
set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/../../../src)
add_subdirectory(${SRC}/api api)
add_subdirectory(${SRC}/audio audio)
qt_add_executable(oriel_a2_harness main.cpp)
target_link_libraries(oriel_a2_harness PRIVATE abp_audio abp_api Qt6::Core Qt6::Network)
set_target_properties(oriel_a2_harness PROPERTIES
    QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/packaging"
    QT_ANDROID_MIN_SDK_VERSION 28
    QT_ANDROID_TARGET_SDK_VERSION 36)
