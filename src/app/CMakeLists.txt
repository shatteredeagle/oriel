# SPDX-License-Identifier: MIT
# oriel_core: every backend object, no QML and no QtQuick/QtGui API (OrielCore). Constructible with a QCoreApplication; the
# Android playback service hosts it with no Activity. Linked by tests that must not need Quick.
# abp_app: the QML-facing glue (AppContext: reader wiring and context properties) over oriel_core. Used by the app and
# the end-to-end test. main.cpp (the executable) is added by the top-level CMakeLists.txt.
find_package(Qt6 REQUIRED COMPONENTS Core Network Qml)

add_library(oriel_core STATIC
    oriel_core.h oriel_core.cpp
    cross_format_service.h cross_format_service.cpp
    app_session.h app_session.cpp
    downloads_controller.h downloads_controller.cpp
    offline_backend.h offline_backend.cpp
    network_monitor.h network_monitor.cpp
    reachability.h reachability.cpp
    app_info.h app_info.cpp
    sync_now.h sync_now.cpp
    single_instance.h single_instance.cpp
)
# the version comes from the top-level project() (cmake/OrielVersion.cmake); a source property so a version change rebuilds one file
set_source_files_properties(app_info.cpp PROPERTIES COMPILE_DEFINITIONS
    "ABP_VERSION=\"${ORIEL_VERSION}\";ABP_BUILD_ID=\"${ORIEL_BUILD_ID}\"")
# Development only: oriel_core.cpp carries the ABP_DEV_FIRE_MEDIA_RESET_MS hook (iOS), so it needs the same switch as main.cpp.
if(ABP_DEV_TOKEN)
    set_property(SOURCE oriel_core.cpp APPEND PROPERTY COMPILE_DEFINITIONS ABP_DEV_TOKEN=1)
endif()
if(ANDROID)
    target_sources(oriel_core PRIVATE android/network_monitor_android.cpp)
endif()
if(IOS)
    enable_language(OBJCXX)
    target_sources(oriel_core PRIVATE ios/network_monitor_ios.mm)
    set_source_files_properties(ios/network_monitor_ios.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(oriel_core PUBLIC "-framework Network" "-framework Foundation")
endif()
set_target_properties(oriel_core PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_compile_features(oriel_core PUBLIC cxx_std_17)
target_include_directories(oriel_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(oriel_core PUBLIC abp_api abp_audio abp_cast abp_downloads Qt6::Core Qt6::Network)

add_library(abp_app STATIC
    app_context.h app_context.cpp
    platform_services.h platform_services.cpp
    update_checker.h update_checker.cpp
    invite_intake.h invite_intake.cpp
)
# -DORIEL_PLAY_BUILD=ON: the Google Play build; Settings, Updates is hidden and nothing is ever fetched from GitHub (docs/updates.md)
option(ORIEL_PLAY_BUILD "Google Play build: no in-app update check" OFF)
if(ORIEL_PLAY_BUILD)
    set_property(SOURCE update_checker.cpp APPEND PROPERTY COMPILE_DEFINITIONS ORIEL_PLAY_BUILD=1)
endif()
if(ANDROID)
    target_sources(abp_app PRIVATE android/platform_services_android.cpp android/update_android.cpp)
endif()
if(IOS)
    target_sources(abp_app PRIVATE ios/platform_services_ios.mm)
    set_source_files_properties(ios/platform_services_ios.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(abp_app PUBLIC "-framework UIKit")
endif()
set_target_properties(abp_app PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_compile_features(abp_app PUBLIC cxx_std_17)
target_include_directories(abp_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(abp_app PUBLIC oriel_core abp_reader Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml)

add_subdirectory(remote)
# Headless core host for the Android service (also built on desktop for its test).
add_subdirectory(android)
