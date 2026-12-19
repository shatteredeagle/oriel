# SPDX-License-Identifier: MIT
# In-app EPUB reader: zip/EPUB loading, rich-text layout, pagination, audio<->text alignment (BookBridge word map).
# Qt Core, Gui (QTextDocument), Network, Quick (the page item). No web engine, no new third-party code.
find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Quick)

add_library(abp_reader STATIC
    inflate.h inflate.cpp
    zip_reader.h zip_reader.cpp
    dom.h dom.cpp
    css.h css.cpp
    epub_book.h epub_book.cpp
    cfi.h cfi.cpp
    chapter_document.h chapter_document.cpp
    word_map.h word_map.cpp
    alignment.h alignment.cpp
    position_converter.h position_converter.cpp
    bookbridge_client.h bookbridge_client.cpp
    paginator.h paginator.cpp
    chapter_fallback.h chapter_fallback.cpp
    reader_controller.h reader_controller.cpp reader_features.cpp
    reader_image_provider.h
    sentence_index.h sentence_index.cpp
    book_search.h book_search.cpp
    annotation_store.h annotation_store.cpp
    tts_engine.h system_tts_engine.cpp
    tts_reader.h tts_reader.cpp
)
set_target_properties(abp_reader PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_compile_features(abp_reader PUBLIC cxx_std_17)
target_include_directories(abp_reader PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(abp_reader PUBLIC Qt6::Core Qt6::Gui Qt6::Network Qt6::Quick)
if(TARGET abp_api)
    target_link_libraries(abp_reader PUBLIC abp_api)
endif()

# Optional text-to-speech ("Listen to any ebook"): see ABP_TTS in the top-level CMakeLists.txt.
if(TARGET Qt6::TextToSpeech)
    target_link_libraries(abp_reader PUBLIC Qt6::TextToSpeech)
    target_compile_definitions(abp_reader PUBLIC ABP_HAVE_TTS=1)
endif()
