# SPDX-License-Identifier: MIT
# Standalone harness: builds abp_api and its tests without the app.
#   cmake -S tests/api/standalone -B build/api -G Ninja && cmake --build build/api -j2 && ctest --test-dir build/api
cmake_minimum_required(VERSION 3.21)
project(abp_api_tests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
enable_testing()
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../../src/api abp_api)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/.. tests)
