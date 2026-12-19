# SPDX-License-Identifier: MIT
# oriel_core_host: the headless core host of the Android playback service (core_host.h). The pieces that need no Android
# (serviceCoreOptions, LastPlayedTracker, startCoreWith) build everywhere so a desktop test covers them; startCore,
# runServiceMain and the JNI parts compile on Android only. Links the audio platform factories from abp_audio.
add_library(oriel_core_host STATIC
    core_host.h core_host.cpp
    last_played.h last_played.cpp
    auto_bridge.h auto_bridge.cpp
    download_notifier.h download_notifier.cpp
)
set_target_properties(oriel_core_host PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_compile_features(oriel_core_host PUBLIC cxx_std_17)
target_include_directories(oriel_core_host PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../.. )
target_link_libraries(oriel_core_host PUBLIC oriel_core oriel_remote Qt6::Core)
if(ABP_DEV_TOKEN)
    target_compile_definitions(oriel_core_host PRIVATE ABP_DEV_TOKEN=1)   # debug-only token seeding (core_host.cpp)
endif()
