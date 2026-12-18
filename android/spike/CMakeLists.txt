# SPDX-License-Identifier: MIT
# THROWAWAY A0 spike. See README.md.
cmake_minimum_required(VERSION 3.21)
project(oriel_spike LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 RemoteObjects)
qt_standard_project_setup(REQUIRES 6.5)
qt_add_executable(oriel_spike main.cpp)
qt_add_qml_module(oriel_spike URI Spike VERSION 1.0 QML_FILES qml/Main.qml)
target_link_libraries(oriel_spike PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::RemoteObjects)
set_target_properties(oriel_spike PROPERTIES
    QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/packaging"
    QT_ANDROID_MIN_SDK_VERSION 28
    QT_ANDROID_TARGET_SDK_VERSION 36)

set(SPIKE_OPENSSL_DIR "$ENV{HOME}/Android/openssl3" CACHE PATH "OpenSSL 3 for Android, <abi>/libssl_3.so")
set_property(TARGET oriel_spike APPEND PROPERTY QT_ANDROID_EXTRA_LIBS
    "${SPIKE_OPENSSL_DIR}/${CMAKE_ANDROID_ARCH_ABI}/libssl_3.so" "${SPIKE_OPENSSL_DIR}/${CMAKE_ANDROID_ARCH_ABI}/libcrypto_3.so")

option(SPIKE_GUI_CORE "Use QGuiApplication in the headless core" OFF)
if(SPIKE_GUI_CORE)
    target_compile_definitions(oriel_spike PRIVATE SPIKE_GUI_CORE=1)
endif()
