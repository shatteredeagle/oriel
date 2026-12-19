# Offscreen screenshots of the phone screens (mockups/render-mobile.sh). Standalone: not part of the app build.
cmake_minimum_required(VERSION 3.21)
project(abp-render-mobile LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC OFF)
find_package(Qt6 REQUIRED COMPONENTS Quick QuickControls2)
add_executable(abp-render-mobile main.cpp)
target_link_libraries(abp-render-mobile PRIVATE Qt6::Quick Qt6::QuickControls2)
