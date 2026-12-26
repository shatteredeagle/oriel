# SPDX-License-Identifier: MIT
# Server layer: HTTP client, realtime socket, models, session. Qt Core + Network only (plus QtKeychain). No GUI dependency.
find_package(Qt6 REQUIRED COMPONENTS Core Network WebSockets)
if(NOT ANDROID AND NOT IOS)   # no QtKeychain on Android or iOS; KeychainTokenStore forwards to the Keystore-backed store
    find_package(Qt6Keychain REQUIRED)   # (platform/android) or the Keychain / Secure Enclave one (platform/ios, docs/ios/PLAN.md 5)
endif()

add_library(abp_api STATIC
    types.h
    abs_parse.h abs_parse.cpp
    abs_client.h abs_client.cpp
    library_model.h library_model.cpp
    library_view_model.h library_view_model.cpp
    chapter_model.h chapter_model.cpp
    token_store.h token_store.cpp
    platform/android/token_store_android.h platform/android/token_store_android.cpp
    session.h session.cpp
    group_model.h group_model.cpp
    bookmark_model.h bookmark_model.cpp
    library_catalog.h library_catalog.cpp
    catalog_search.h catalog_search.cpp
    catalog_store.h catalog_store.cpp
    browse_snapshot.h browse_snapshot.cpp
    book_merge.h book_merge.cpp
    cover_cache.h cover_cache.cpp
    ebook_pending.h ebook_pending.cpp
    finished_marks.h finished_marks.cpp
    audio_pending.h audio_pending.cpp
    audio_sync.h audio_sync.cpp
    cross_format.h cross_format.cpp
    realtime_client.h realtime_client.cpp
    request_gate.h request_gate.cpp
    stream_proxy.h stream_proxy.cpp
    device_identity.h device_identity.cpp
    gateway_api.h gateway_api.cpp
    pairing_client.h pairing_client.cpp
    gateway_session.h gateway_session.cpp
    gateway_manager.h gateway_manager.cpp
    qr_code.h qr_code.cpp
    sig_format.h sig_format.cpp
    platform/android/device_key_android.h platform/android/device_key_android.cpp
    ${CMAKE_SOURCE_DIR}/third_party/qrcodegen/qrcodegen.cpp
    ${CMAKE_SOURCE_DIR}/third_party/micro-ecc/uECC.c
)
# micro-ecc (BSD-2-Clause, third_party/micro-ecc): ECDSA P-256 for the device key of the pairing gateway. Only secp256r1 is built.
target_compile_definitions(abp_api PRIVATE uECC_SUPPORTS_secp160r1=0 uECC_SUPPORTS_secp192r1=0 uECC_SUPPORTS_secp224r1=0
    uECC_SUPPORTS_secp256k1=0 uECC_ASM=0 uECC_SUPPORT_COMPRESSED_POINT=0)
target_include_directories(abp_api PRIVATE ${CMAKE_SOURCE_DIR}/third_party/micro-ecc ${CMAKE_SOURCE_DIR}/third_party/qrcodegen)
set_target_properties(abp_api PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(abp_api PRIVATE ORIEL_APP_VERSION="${ORIEL_VERSION}")   # sent as clientVersion in deviceInfo
target_compile_features(abp_api PUBLIC cxx_std_17)
target_include_directories(abp_api PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(abp_api PUBLIC Qt6::Core Qt6::Network Qt6::WebSockets)
if(NOT ANDROID AND NOT IOS)
    target_link_libraries(abp_api PUBLIC Qt6Keychain::Qt6Keychain)
else()
    target_compile_definitions(abp_api PUBLIC ABP_NO_KEYCHAIN=1)
endif()
if(IOS)
    enable_language(OBJCXX)
    target_sources(abp_api PRIVATE platform/ios/apple_keychain.h platform/ios/apple_keychain.mm)
    set_source_files_properties(platform/ios/apple_keychain.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(abp_api PUBLIC "-framework Security" "-framework Foundation")
endif()
