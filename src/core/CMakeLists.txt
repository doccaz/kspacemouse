# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-License-Identifier: BSD-3-Clause

add_library(kspacemouse_core STATIC
    spnavprotocol.h
    spnavclient.h
    spnavclient.cpp
    spnavconfig.h
    spnavconfig.cpp
    deviceinfo.h
    deviceinfo.cpp
)
target_include_directories(kspacemouse_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kspacemouse_core PUBLIC Qt6::Core Qt6::Network)
set_target_properties(kspacemouse_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
