# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-License-Identifier: BSD-3-Clause

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Quick QuickControls2)
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS KCMUtils I18n CoreAddons Kirigami)

kcmutils_add_qml_kcm(kcm_kspacemouse SOURCES kcm.h kcm.cpp)
target_link_libraries(kcm_kspacemouse PRIVATE kspacemouse_model Qt6::Quick KF6::KCMUtilsQuick KF6::I18n KF6::CoreAddons)
