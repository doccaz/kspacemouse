# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-License-Identifier: BSD-3-Clause

add_library(kspacemouse_daemoncore STATIC daemoncore.h daemoncore.cpp daemondbus.h daemondbus.cpp kwintracker.h kwintracker.cpp profileapplier.h profileapplier.cpp bridgeservice.h bridgeservice.cpp actionengine.h actionengine.cpp radialmenu.h radialmenu.cpp joystickservice.h joystickservice.cpp joystickprofilebinder.h joystickprofilebinder.cpp joysticksettings.h joysticksettings.cpp joystickmanager.h joystickmanager.cpp)
target_include_directories(kspacemouse_daemoncore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kspacemouse_daemoncore PUBLIC kspacemouse_core kspacemouse_profiles kspacemouse_bridge kspacemouse_actions Qt6::DBus)
set_target_properties(kspacemouse_daemoncore PROPERTIES POSITION_INDEPENDENT_CODE ON)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Widgets)
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS CoreAddons DBusAddons I18n Notifications StatusNotifierItem)

add_executable(kspacemouse-daemon main.cpp)
target_compile_definitions(kspacemouse-daemon PRIVATE KSPACEMOUSE_VERSION="${PROJECT_VERSION}"
    KSPACEMOUSE_DEV_SCRIPT="${CMAKE_SOURCE_DIR}/data/kspacemouse-tracker.js")
target_link_libraries(kspacemouse-daemon PRIVATE kspacemouse_daemoncore kspacemouse_overlay Qt6::Widgets
    KF6::CoreAddons KF6::DBusAddons KF6::I18n KF6::Notifications KF6::StatusNotifierItem)

install(TARGETS kspacemouse-daemon ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(FILES ${CMAKE_SOURCE_DIR}/data/kspacemouse.notifyrc DESTINATION ${KDE_INSTALL_KNOTIFYRCDIR})
install(FILES ${CMAKE_SOURCE_DIR}/data/org.kde.kspacemouse.desktop DESTINATION ${KDE_INSTALL_APPDIR})
configure_file(${CMAKE_SOURCE_DIR}/data/kspacemouse-daemon.service.in ${CMAKE_BINARY_DIR}/kspacemouse-daemon.service @ONLY)
install(FILES ${CMAKE_BINARY_DIR}/kspacemouse-daemon.service DESTINATION ${KDE_INSTALL_SYSTEMDUSERUNITDIR})
install(FILES ${CMAKE_SOURCE_DIR}/data/kspacemouse-tracker.js DESTINATION ${KDE_INSTALL_DATADIR}/kspacemouse)
# Button actions send input through /dev/uinput; this grants the person at the machine access to it.
set(KSPACEMOUSE_UDEV_RULES_DIR "${CMAKE_INSTALL_PREFIX}/lib/udev/rules.d" CACHE PATH "Where the udev rule for /dev/uinput is installed")
install(FILES ${CMAKE_SOURCE_DIR}/data/70-kspacemouse-uinput.rules DESTINATION ${KSPACEMOUSE_UDEV_RULES_DIR})
install(FILES ${CMAKE_SOURCE_DIR}/data/icons/kspacemouse.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps)
install(FILES ${CMAKE_SOURCE_DIR}/data/org.kde.kspacemouse.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})
