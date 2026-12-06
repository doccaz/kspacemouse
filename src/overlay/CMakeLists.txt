# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-License-Identifier: BSD-3-Clause

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Quick)
find_package(LayerShellQt QUIET)

add_library(kspacemouse_overlay STATIC radialoverlay.h radialoverlay.cpp)
qt_add_resources(kspacemouse_overlay overlay_qml PREFIX /kspacemouse FILES RadialOverlay.qml)
target_include_directories(kspacemouse_overlay PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kspacemouse_overlay PUBLIC kspacemouse_daemoncore Qt6::Quick)
set_target_properties(kspacemouse_overlay PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(LayerShellQt_FOUND)
    target_link_libraries(kspacemouse_overlay PUBLIC LayerShellQt::Interface)
    target_compile_definitions(kspacemouse_overlay PUBLIC KSPACEMOUSE_HAVE_LAYERSHELL)
    if(LayerShellQt_VERSION VERSION_GREATER_EQUAL 6.6)
        target_compile_definitions(kspacemouse_overlay PUBLIC KSPACEMOUSE_LAYERSHELL_ACTIVE_SCREEN)
    endif()
else()
    message(STATUS "LayerShellQt not found: the radial menu overlay will be a plain always-on-top window")
endif()
