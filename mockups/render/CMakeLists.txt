# Offscreen screenshot harness for the QML UI. Standalone: not part of the app build.
#   cmake -S mockups/render -B build/mockups-render && cmake --build build/mockups-render -j2
cmake_minimum_required(VERSION 3.21)
project(abp-render LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC OFF)
find_package(Qt6 REQUIRED COMPONENTS Quick QuickControls2)
add_executable(abp-render main.cpp)
target_link_libraries(abp-render PRIVATE Qt6::Quick Qt6::QuickControls2)

# Phone Now Playing sheets (mockups/mobile/NpScene.qml)
add_executable(abp-render-mobile mobile_main.cpp)
target_link_libraries(abp-render-mobile PRIVATE Qt6::Quick Qt6::QuickControls2)
