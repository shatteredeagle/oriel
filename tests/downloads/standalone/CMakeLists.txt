# SPDX-License-Identifier: MIT
# Builds only the downloads lane + its tests (no QML/Multimedia/Keychain needed).
#   cmake -S tests/downloads/standalone -B /tmp/abp-downloads-build -G Ninja
cmake_minimum_required(VERSION 3.21)
project(abp-downloads-tests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.10 REQUIRED COMPONENTS Core Network Test)
enable_testing()
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
# Stand-in for abp_api: types.h declares a QObject, so something must moc it.
file(WRITE ${CMAKE_BINARY_DIR}/types_stub.cpp "#include \"types.h\"\n")
add_library(abp_api STATIC ${CMAKE_BINARY_DIR}/types_stub.cpp)
set_target_properties(abp_api PROPERTIES AUTOMOC ON)
target_include_directories(abp_api PUBLIC ${REPO}/src/api)
target_link_libraries(abp_api PUBLIC Qt6::Core)
add_subdirectory(${REPO}/src/downloads src-downloads)
add_subdirectory(${REPO}/tests/downloads tests-downloads)
