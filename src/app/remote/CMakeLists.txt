# SPDX-License-Identifier: MIT
# oriel_remote: the IPC between the headless core and a UI process (docs/mobile/ipc-protocol.md). QtCore + QtNetwork only
# (QLocalSocket), so it builds for desktop and Android unchanged.
add_library(oriel_remote STATIC
    protocol.h protocol.cpp
    core_server.h core_server.cpp
    core_client.h core_client.cpp
)
set_target_properties(oriel_remote PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_compile_features(oriel_remote PUBLIC cxx_std_17)
target_include_directories(oriel_remote PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(oriel_remote PUBLIC oriel_core Qt6::Core Qt6::Network)
