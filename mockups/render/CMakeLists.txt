# Offscreen screenshot harness for the QML UI. Standalone: not part of the app build.
#   cmake -S mockups/render -B build/mockups-render && cmake --build build/mockups-render -j2
cmake_minimum_required(VERSION 3.21)
project(abp-render LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC OFF)
find_package(Qt6 REQUIRED COMPONENTS Quick QuickControls2)
add_executable(abp-render main.cpp)
target_link_libraries(abp-render PRIVATE Qt6::Quick Qt6::QuickControls2)

# Phone shell renderer: scenes are JSON files (mockups/render/scenes/*.json), see the header of mobile.cpp.
add_executable(abp-render-mobile mobile.cpp)
# Phone Now Playing sheets (mockups/mobile/NpScene.qml)
add_executable(abp-render-np mobile_main.cpp)
target_link_libraries(abp-render-mobile PRIVATE Qt6::Quick Qt6::QuickControls2)
target_link_libraries(abp-render-np PRIVATE Qt6::Quick Qt6::QuickControls2)
# Sign-in onboarding sketch (mockups/onboarding/OnboardingScene.qml)
add_executable(abp-render-onboarding onboarding.cpp)
target_link_libraries(abp-render-onboarding PRIVATE Qt6::Quick Qt6::QuickControls2)
