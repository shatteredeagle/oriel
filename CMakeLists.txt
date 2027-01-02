# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.21)
# The version below is the single source of truth (docs/releasing.md): the app, the Android
# versionName/versionCode and every package take it from here.
if(CMAKE_SYSTEM_NAME STREQUAL "iOS" AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET 18.0 CACHE STRING "Qt 6.12 supports iOS 18 and later")   # before project()
endif()
project(oriel VERSION 0.3.3 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Derives ABP_VERSION (semver, compiled in), ORIEL_BUILD_ID (git hash on dev builds), ORIEL_VERSION_CODE.
# Release scripts may pass -DABP_VERSION=<tag version>; -DORIEL_RELEASE=ON drops the build metadata.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(OrielVersion)
oriel_resolve_version()

# Development only: lets ABP_DEV_SERVER + ABP_DEV_TOKEN_FILE sign in without the keychain (desktop), and on Android lets
# <filesDir>/dev-seed.json seed the Keystore store (core_host.cpp). Off by default, so no release build contains it.
option(ABP_DEV_TOKEN "Enable the ABP_DEV_TOKEN_FILE sign-in override (development builds only)" OFF)
option(ABP_BUILD_TESTS "Build the QtTest suites and register them with ctest" ON)

# Minimum Qt 6.10: the tested floor (6.10.3 and 6.12.1). The code itself needs 6.6 (QTextToSpeech::engineCapabilities) and the phone
# shell 6.9 (SafeArea); nothing older than 6.10 is built or tested anywhere.
if(IOS)
    # iOS: AVPlayer plays the audio (src/audio/platform/ios); Qt Multimedia, with its bundled-FFmpeg-only plugin, is not used.
    # The tests are host (macOS) builds, not cross-built.
    set(ABP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    find_package(Qt6 6.10 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 WebSockets)
else()
    find_package(Qt6 6.10 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 Multimedia WebSockets)
endif()
if(ABP_BUILD_TESTS)
    find_package(Qt6 6.10 REQUIRED COMPONENTS Test)
    enable_testing()
endif()

# Optional text-to-speech ("Listen to any ebook"). ABP_TTS: AUTO (use Qt TextToSpeech when installed), ON (require it),
# OFF. Without the module the speech engine compiles out, TtsReader reports `available` false and the Listen button
# never shows. Found here (top level) so the imported target is visible to every lane and test.
set(ABP_TTS AUTO CACHE STRING "Qt TextToSpeech for reading ebooks aloud: AUTO, ON or OFF")
set_property(CACHE ABP_TTS PROPERTY STRINGS AUTO ON OFF)
if(NOT ABP_TTS STREQUAL "OFF")
    find_package(Qt6 6.10 QUIET COMPONENTS TextToSpeech)
    if(TARGET Qt6::TextToSpeech)
        message(STATUS "Qt TextToSpeech found: Listen to any ebook is enabled")
    elseif(ABP_TTS STREQUAL "ON")
        message(FATAL_ERROR "ABP_TTS=ON but Qt6 TextToSpeech was not found")
    else()
        message(STATUS "Qt TextToSpeech not found: Listen to any ebook is compiled out")
    endif()
endif()
qt_standard_project_setup(REQUIRES 6.10)
if(QT_KNOWN_POLICY_QTP0004)   # Qt 6.8+: subdirectories of qml/ get their own qmldir
    qt_policy(SET QTP0004 NEW)
endif()

# Lane libraries. Each lane owns its own CMakeLists.txt and must define the target
# named here; a missing lane is reported, and the app still configures.
foreach(lane api audio cast downloads reader)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/${lane}/CMakeLists.txt")
        add_subdirectory(src/${lane})
    else()
        message(WARNING "src/${lane}/CMakeLists.txt not found: target abp_${lane} is missing")
    endif()
endforeach()

if(TARGET abp_api AND TARGET abp_audio AND TARGET abp_downloads AND TARGET abp_reader)
    add_subdirectory(src/app)   # wiring library (abp_app), also used by tests/e2e
else()
    message(FATAL_ERROR "oriel needs the api, audio, downloads and reader libraries")
endif()

if(ABP_BUILD_TESTS)
    foreach(lane api audio cast downloads reader qa e2e app remote)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/${lane}/CMakeLists.txt")
            add_subdirectory(tests/${lane})
        endif()
    endforeach()
endif()

# ---- app -------------------------------------------------------------------
set(ABP_APP_SOURCES src/app/main.cpp)
if(WIN32)
    list(APPEND ABP_APP_SOURCES packaging/windows/oriel.rc)
endif()
qt_add_executable(oriel ${ABP_APP_SOURCES})
if(WIN32)   # VERSIONINFO in packaging/windows/oriel.rc
    string(REPLACE "." "," _rc_ver "${ORIEL_VERSION_CORE}.0")
    target_compile_definitions(oriel PRIVATE ORIEL_RC_VERSION_NUMERIC=${_rc_ver} ORIEL_RC_VERSION_STRING="${ORIEL_VERSION_FULL}")
endif()

target_include_directories(oriel PRIVATE src)
target_link_libraries(oriel PRIVATE
    Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::WebSockets)
if(NOT IOS)
    target_link_libraries(oriel PRIVATE Qt6::Multimedia)
endif()

target_link_libraries(oriel PRIVATE abp_app abp_remote_app oriel_remote abp_api abp_audio abp_downloads abp_reader)
if(ANDROID)
    target_link_libraries(oriel PRIVATE oriel_core_host)   # runServiceMain for the ":core" process (main() dispatches on "-service")
endif()

# Development only: lets ABP_DEV_SERVER + ABP_DEV_TOKEN_FILE sign in without the keychain. Off by default,
# so no release build contains it.
if(ABP_DEV_TOKEN)
    target_compile_definitions(oriel PRIVATE ABP_DEV_TOKEN=1)
endif()

# The UI lane owns qml/. Every .qml file and asset under it goes into the module,
# keeping its path relative to qml/ so Main.qml is OrielUi/Main.qml.
file(GLOB_RECURSE ABP_QML_FILES CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/qml" "qml/*.qml")
file(GLOB_RECURSE ABP_QML_ASSETS CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/qml"
    "qml/*.png" "qml/*.svg" "qml/*.jpg" "qml/*.ttf" "qml/*.otf" "qml/*.js")
if(ABP_QML_FILES)
    set(_abs_qml "")
    foreach(f IN LISTS ABP_QML_FILES ABP_QML_ASSETS)
        set_source_files_properties("qml/${f}" PROPERTIES QT_RESOURCE_ALIAS "${f}")
        list(APPEND _abs_qml "qml/${f}")
    endforeach()
    set(_abs_qml_files "")
    set(_abs_res_files "")
    foreach(f IN LISTS _abs_qml)
        if(f MATCHES "\\.(qml|js)$")
            list(APPEND _abs_qml_files "${f}")
        else()
            list(APPEND _abs_res_files "${f}")
        endif()
    endforeach()
    set_source_files_properties(qml/components/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
    qt_add_qml_module(oriel
        URI OrielUi
        VERSION 1.0
        QML_FILES ${_abs_qml_files}
        RESOURCES ${_abs_res_files}
    )
    # No NO_RESOURCE_TARGET_PATH: the module must live at qrc:/qt/qml/OrielUi (the default import path of
    # every Qt app). With it the files sit at qrc:/ and the module is only found when ./OrielUi/qmldir
    # happens to be next to the executable (the dev build tree), never inside a macOS bundle.
    target_compile_definitions(oriel PRIVATE ABP_HAVE_QML=1)
else()
    message(WARNING "qml/ has no .qml files yet: the app will start without a UI")
endif()

# Android (A0 spike): OpenSSL 3 for Qt's TLS backend. Qt ships the openssl backend plugin but not libssl/libcrypto;
# point ABP_ANDROID_OPENSSL_DIR at a folder with <abi>/libssl_3.so and libcrypto_3.so (docs/mobile/a0-setup.md).
if(ANDROID)
    if(QT_KNOWN_POLICY_QTP0002)
        qt_policy(SET QTP0002 NEW)
    endif()
    set(ABP_ANDROID_OPENSSL_DIR "" CACHE PATH "Folder with <abi>/libssl_3.so and libcrypto_3.so (OpenSSL 3 for Android)")
    if(ABP_ANDROID_OPENSSL_DIR)
        set_property(TARGET oriel APPEND PROPERTY QT_ANDROID_EXTRA_LIBS
            "${ABP_ANDROID_OPENSSL_DIR}/${CMAKE_ANDROID_ARCH_ABI}/libssl_3.so"
            "${ABP_ANDROID_OPENSSL_DIR}/${CMAKE_ANDROID_ARCH_ABI}/libcrypto_3.so")
    else()
        message(WARNING "ABP_ANDROID_OPENSSL_DIR not set: https will not work in this APK")
    endif()
    # Java (Media3 service, ExoPlayer bridge), manifest, gradle and resources: packaging/android (docs/mobile/android-design.md 11).
    set_target_properties(oriel PROPERTIES
        QT_ANDROID_MIN_SDK_VERSION 28 QT_ANDROID_TARGET_SDK_VERSION 36
        QT_ANDROID_COMPILE_SDK_VERSION android-37.0   # androidx.core 1.20 needs compileSdk 37; targetSdk stays 36
        QT_ANDROID_VERSION_NAME "${ORIEL_VERSION_FULL}"
        QT_ANDROID_VERSION_CODE ${ORIEL_VERSION_CODE}
        QT_ANDROID_PACKAGE_NAME org.oriel.client
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/packaging/android")
endif()

qt_add_resources(oriel abp_icons PREFIX /icons BASE packaging/icons FILES packaging/icons/oriel.svg)
# Settings -> About -> Licences shows this file (qrc:/legal/THIRD-PARTY-NOTICES.md).
# The licence texts ride along too, so the APK (which has no doc folder) carries the Apache-2.0 and BSD texts.
file(GLOB _abp_legal_texts RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/*.txt")
qt_add_resources(oriel abp_legal PREFIX /legal BASE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES THIRD-PARTY-NOTICES.md ${_abp_legal_texts})

set_target_properties(oriel PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_BUNDLE_NAME "Oriel"
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.oriel.client"
    MACOSX_BUNDLE_BUNDLE_VERSION "${ORIEL_VERSION_CORE}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${ORIEL_VERSION_CORE}"
    MACOSX_BUNDLE_ICON_FILE "oriel"
)
if(IOS)
    include(cmake/OrielIos.cmake)   # Info.plist, asset catalog, signing, CarPlay switch (docs/ios/build-ios.md)
elseif(APPLE)
    set_target_properties(oriel PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in")
    # packaging/macos/build-dmg.sh generates oriel.icns from the PNG before building.
    set(_icns "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/oriel.icns")
    if(EXISTS "${_icns}")
        target_sources(oriel PRIVATE "${_icns}")
        set_source_files_properties("${_icns}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    endif()
endif()

if(APPLE)   # licence texts inside oriel.app/Contents/Resources/licenses (iOS bundles are flat: oriel.app/licenses)
    if(IOS)
        set(_lic_dir licenses)
    else()
        set(_lic_dir Resources/licenses)
    endif()
    file(GLOB _lic_texts "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/*.txt")
    foreach(f LICENSE THIRD-PARTY-NOTICES.md)
        target_sources(oriel PRIVATE "${f}")
        set_source_files_properties("${f}" PROPERTIES MACOSX_PACKAGE_LOCATION ${_lic_dir})
    endforeach()
    target_sources(oriel PRIVATE ${_lic_texts})
    set_source_files_properties(${_lic_texts} PROPERTIES MACOSX_PACKAGE_LOCATION ${_lic_dir}/LICENSES)
endif()

# Linux install layout, used by the AppImage script (DESTDIR=AppDir, prefix /usr).
include(GNUInstallDirs)
install(TARGETS oriel BUNDLE DESTINATION . RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(UNIX AND NOT APPLE)
    install(FILES packaging/linux/oriel.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES packaging/icons/oriel.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endif()
# Licence texts and third-party notices travel with every package (docs/licensing.md).
set(ABP_LICENSE_FILES LICENSE THIRD-PARTY-NOTICES.md)
file(GLOB ABP_LICENSE_TEXTS "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/*.txt")
if(UNIX AND NOT APPLE)
    install(FILES ${ABP_LICENSE_FILES} DESTINATION ${CMAKE_INSTALL_DOCDIR})
    install(FILES ${ABP_LICENSE_TEXTS} DESTINATION ${CMAKE_INSTALL_DOCDIR}/LICENSES)
endif()
if(WIN32)
    # `cmake --install build\release --prefix <dir>` gives <dir>\bin\oriel.exe plus the Qt
    # runtime (windeployqt through Qt's deploy script, QML imports from the app's own module).
    # packaging/windows/build-windows.ps1 stages with windeployqt directly and does not need this.
    install(FILES ${ABP_LICENSE_FILES} DESTINATION licenses)
    install(FILES ${ABP_LICENSE_TEXTS} DESTINATION licenses/LICENSES)
    qt_generate_deploy_qml_app_script(TARGET oriel
        OUTPUT_SCRIPT _abp_win_deploy_script
        NO_TRANSLATIONS)
    install(SCRIPT ${_abp_win_deploy_script})
endif()
