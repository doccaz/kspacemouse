# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-License-Identifier: BSD-3-Clause

# What a button does on the desktop: the action model and the input sender behind it. Qt Core only.
add_library(kspacemouse_actions STATIC
    action.h action.cpp
    inputsender.h
    joystickmapper.h joystickmapper.cpp
    joysticksender.h joysticksender.cpp
    uinputjoystick.h uinputjoystick.cpp
    radialgeometry.h radialgeometry.cpp
    uinputsender.h uinputsender.cpp)
target_include_directories(kspacemouse_actions PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kspacemouse_actions PUBLIC Qt6::Core)
set_target_properties(kspacemouse_actions PROPERTIES POSITION_INDEPENDENT_CODE ON)
