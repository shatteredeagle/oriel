# SPDX-License-Identifier: MIT
# abp_cast: the Cast v2 sender (docs/cast-design.md). Qt Core + Network only, so desktop, Android and tests share it.
#   cast_message   CastMessage protobuf codec and framing (hand written)
#   cast_channel   TLS on port 8009, heartbeat
#   cast_session   connect, launch Default Media Receiver, LOAD/PLAY/PAUSE/SEEK/rate, status, reconnect
#   cast_audio_output / routing_audio_output / cast_controller: the IAudioOutput side and the core's casting surface
find_package(Qt6 REQUIRED COMPONENTS Core Network)
set(CMAKE_AUTOMOC ON)

add_library(abp_cast STATIC
    cast_message.h cast_message.cpp
    cast_channel.h cast_channel.cpp
    cast_session.h cast_session.cpp
    cast_discovery.h
    cast_audio_output.h cast_audio_output.cpp
    routing_audio_output.h routing_audio_output.cpp
    cast_controller.h cast_controller.cpp
)
if(ANDROID)
    target_sources(abp_cast PRIVATE android/android_cast_discovery.h android/android_cast_discovery.cpp)
endif()
set_target_properties(abp_cast PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_features(abp_cast PUBLIC cxx_std_17)
target_include_directories(abp_cast PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>)
target_link_libraries(abp_cast PUBLIC abp_audio Qt6::Core Qt6::Network)
