# SPDX-License-Identifier: MIT
# Build and test the audio lane on its own:
#   cmake -S tests/audio/standalone -B build-audio -G Ninja
#   nice -n 19 ionice -c3 cmake --build build-audio -j2 && ctest --test-dir build-audio --output-on-failure
cmake_minimum_required(VERSION 3.21)
project(abp_audio_standalone LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()
# PlayerController uses abp::ChapterModel and abp::BookmarkModel from the api lane.
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../src/api ${CMAKE_BINARY_DIR}/api)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../src/audio ${CMAKE_BINARY_DIR}/audio)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/.. ${CMAKE_BINARY_DIR}/tests)
