# SPDX-License-Identifier: MIT
# Wiring shared by the app and the end-to-end test: builds the backend objects and connects them.
# main.cpp (the executable) is added by the top-level CMakeLists.txt.
find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml)

add_library(abp_app STATIC
    app_context.h app_context.cpp
    app_session.h app_session.cpp
    downloads_controller.h downloads_controller.cpp
    offline_backend.h offline_backend.cpp
)
set_target_properties(abp_app PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_compile_features(abp_app PUBLIC cxx_std_17)
target_include_directories(abp_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(abp_app PUBLIC abp_api abp_audio abp_downloads abp_reader Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml)
