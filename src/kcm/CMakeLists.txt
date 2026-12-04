# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-License-Identifier: BSD-3-Clause

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Quick QuickControls2)
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS KCMUtils I18n CoreAddons Kirigami)

# The plugin metadata carries the release number (shown by System Settings' About dialog and on the Overview tab). The
# macro below wants the file in the source tree, so it is kept by hand; this stops it drifting from the project version.
file(READ kcm_kspacemouse.json kcm_metadata)
if(NOT kcm_metadata MATCHES "\"Version\": \"${PROJECT_VERSION}\"")
    message(FATAL_ERROR "src/kcm/kcm_kspacemouse.json must say \"Version\": \"${PROJECT_VERSION}\" (the project version)")
endif()
kcmutils_add_qml_kcm(kcm_kspacemouse SOURCES kcm.h kcm.cpp)
target_link_libraries(kcm_kspacemouse PRIVATE kspacemouse_model Qt6::Quick KF6::KCMUtilsQuick KF6::I18n KF6::CoreAddons)
