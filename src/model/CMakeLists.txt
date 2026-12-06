# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-License-Identifier: BSD-3-Clause

find_package(PkgConfig REQUIRED)
pkg_check_modules(XKBCOMMON REQUIRED IMPORTED_TARGET xkbcommon)

add_library(kspacemouse_model STATIC settingsmodel.h settingsmodel.cpp profilesmodel.h profilesmodel.cpp daemonlink.h daemonlink.cpp savecoordinator.h savecoordinator.cpp radialspec.h radialspec.cpp)
target_include_directories(kspacemouse_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kspacemouse_model PUBLIC kspacemouse_daemoncore kspacemouse_actions PkgConfig::XKBCOMMON)
set_target_properties(kspacemouse_model PROPERTIES POSITION_INDEPENDENT_CODE ON)
