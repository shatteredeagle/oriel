# SPDX-License-Identifier: MIT
# Offline listening: download manager + model. Qt Core + Network only, no UI dependency.
# types.h (src/api) is included as "api/types.h"; its moc output comes from abp_api when that target exists.
find_package(Qt6 REQUIRED COMPONENTS Core Network)

add_library(abp_downloads STATIC
    download_source.h
    download_manager.h download_manager.cpp
    download_model.h download_model.cpp
    abs_item_source.h abs_item_source.cpp
    storage_info.h storage_info.cpp
)
set_target_properties(abp_downloads PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_compile_features(abp_downloads PUBLIC cxx_std_17)
target_include_directories(abp_downloads PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(abp_downloads PUBLIC Qt6::Core Qt6::Network)
if(TARGET abp_api)
    target_link_libraries(abp_downloads PUBLIC abp_api)
endif()
