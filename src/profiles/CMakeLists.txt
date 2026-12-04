# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-License-Identifier: BSD-3-Clause

add_library(kspacemouse_profiles STATIC
    profile.h profilematcher.h profilematcher.cpp profilestore.h profilestore.cpp profileengine.h profileengine.cpp profiletemplates.h profiletemplates.cpp)
target_include_directories(kspacemouse_profiles PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kspacemouse_profiles PUBLIC kspacemouse_actions Qt6::Core)
set_target_properties(kspacemouse_profiles PROPERTIES POSITION_INDEPENDENT_CODE ON)
