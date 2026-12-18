# SPDX-License-Identifier: MIT
# Server layer: HTTP client, models, session. Qt Core + Network only (plus QtKeychain). No GUI dependency.
find_package(Qt6 REQUIRED COMPONENTS Core Network)
find_package(Qt6Keychain REQUIRED)

add_library(abp_api STATIC
    types.h
    abs_parse.h abs_parse.cpp
    abs_client.h abs_client.cpp
    library_model.h library_model.cpp
    chapter_model.h chapter_model.cpp
    token_store.h token_store.cpp
    session.h session.cpp
    group_model.h group_model.cpp
    bookmark_model.h bookmark_model.cpp
    library_catalog.h library_catalog.cpp
    book_merge.h book_merge.cpp
    cover_cache.h cover_cache.cpp
    ebook_pending.h ebook_pending.cpp
)
set_target_properties(abp_api PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_compile_features(abp_api PUBLIC cxx_std_17)
target_include_directories(abp_api PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(abp_api PUBLIC Qt6::Core Qt6::Network Qt6Keychain::Qt6Keychain)
