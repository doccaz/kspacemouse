# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-License-Identifier: BSD-3-Clause

add_library(fakespnavserver STATIC fakespnavserver.h fakespnavserver.cpp)
target_include_directories(fakespnavserver PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(fakespnavserver PUBLIC kspacemouse_core Qt6::Network)

add_executable(tst_spnavclient tst_spnavclient.cpp)
target_link_libraries(tst_spnavclient PRIVATE fakespnavserver Qt6::Test)
add_test(NAME tst_spnavclient COMMAND tst_spnavclient)

add_executable(tst_spnavconfig tst_spnavconfig.cpp)
target_link_libraries(tst_spnavconfig PRIVATE fakespnavserver Qt6::Test)
add_test(NAME tst_spnavconfig COMMAND tst_spnavconfig)

add_executable(tst_daemoncore tst_daemoncore.cpp)
target_link_libraries(tst_daemoncore PRIVATE fakespnavserver kspacemouse_daemoncore Qt6::Test)
add_test(NAME tst_daemoncore COMMAND tst_daemoncore)

add_executable(tst_daemondbus tst_daemondbus.cpp)
target_link_libraries(tst_daemondbus PRIVATE fakespnavserver kspacemouse_daemoncore kspacemouse_actions Qt6::Test Qt6::DBus)
find_program(DBUS_RUN_SESSION dbus-run-session)
if(DBUS_RUN_SESSION)
    add_test(NAME tst_daemondbus COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:tst_daemondbus>)
else()
    add_test(NAME tst_daemondbus COMMAND tst_daemondbus)
endif()

add_executable(tst_settingsmodel tst_settingsmodel.cpp)
target_link_libraries(tst_settingsmodel PRIVATE fakespnavserver kspacemouse_model Qt6::Test)
add_test(NAME tst_settingsmodel COMMAND tst_settingsmodel)

find_package(Qt6 ${QT_MIN_VERSION} QUIET COMPONENTS Quick QuickControls2)
find_package(KF6I18n QUIET)
if(Qt6Quick_FOUND AND KF6I18n_FOUND)
    add_executable(tst_kcmqml tst_kcmqml.cpp bridgetesthelpers.h)
    target_link_libraries(tst_kcmqml PRIVATE fakespnavserver kspacemouse_model kspacemouse_daemoncore Qt6::Test Qt6::Quick Qt6::Gui KF6::I18n KF6::I18nQml)
    target_compile_definitions(tst_kcmqml PRIVATE KCM_QML_MAIN="${CMAKE_SOURCE_DIR}/src/kcm/ui/main.qml" KCM_QML_DIR="${CMAKE_SOURCE_DIR}/src/kcm/ui" KSM_VERSION="${PROJECT_VERSION}")
    if(DBUS_RUN_SESSION)
        add_test(NAME tst_kcmqml COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:tst_kcmqml>)
    else()
        add_test(NAME tst_kcmqml COMMAND tst_kcmqml)
    endif()
    set_tests_properties(tst_kcmqml PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_NO_XDG_DESKTOP_PORTAL=1")
endif()

add_executable(tst_profiles tst_profiles.cpp)
target_link_libraries(tst_profiles PRIVATE kspacemouse_profiles Qt6::Test)
add_test(NAME tst_profiles COMMAND tst_profiles)
# The test tables use plain string literals for brevity; the library itself stays strict.
target_compile_options(tst_profiles PRIVATE -UQT_NO_CAST_FROM_ASCII -UQT_NO_CAST_FROM_BYTEARRAY)

add_executable(tst_profileapplier tst_profileapplier.cpp)
target_link_libraries(tst_profileapplier PRIVATE fakespnavserver kspacemouse_daemoncore Qt6::Test)
add_test(NAME tst_profileapplier COMMAND tst_profileapplier)

add_executable(tst_profilesmodel tst_profilesmodel.cpp)
target_link_libraries(tst_profilesmodel PRIVATE kspacemouse_model Qt6::Test)
add_test(NAME tst_profilesmodel COMMAND tst_profilesmodel)

add_executable(tst_daemonlink tst_daemonlink.cpp fakejoystick.h)
target_link_libraries(tst_daemonlink PRIVATE fakespnavserver kspacemouse_model Qt6::Test Qt6::DBus)
if(DBUS_RUN_SESSION)
    add_test(NAME tst_daemonlink COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:tst_daemonlink>)
else()
    add_test(NAME tst_daemonlink COMMAND tst_daemonlink)
endif()

add_executable(tst_savecoordinator tst_savecoordinator.cpp)
target_link_libraries(tst_savecoordinator PRIVATE fakespnavserver kspacemouse_model Qt6::Test Qt6::DBus)
if(DBUS_RUN_SESSION)
    add_test(NAME tst_savecoordinator COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:tst_savecoordinator>)
else()
    add_test(NAME tst_savecoordinator COMMAND tst_savecoordinator)
endif()

add_executable(tst_wamp tst_wamp.cpp faketransport.h)
target_link_libraries(tst_wamp PRIVATE kspacemouse_bridge Qt6::Test)
add_test(NAME tst_wamp COMMAND tst_wamp)

add_executable(tst_viewmath tst_viewmath.cpp)
target_link_libraries(tst_viewmath PRIVATE kspacemouse_bridge Qt6::Test)
target_compile_definitions(tst_viewmath PRIVATE KSM_GOLDEN_FILE="${CMAKE_CURRENT_SOURCE_DIR}/data/viewmath_golden.json")
add_test(NAME tst_viewmath COMMAND tst_viewmath)

add_executable(tst_bridgecontroller tst_bridgecontroller.cpp faketransport.h)
target_link_libraries(tst_bridgecontroller PRIVATE kspacemouse_bridge Qt6::Test)
add_test(NAME tst_bridgecontroller COMMAND tst_bridgecontroller)

add_executable(tst_bridgecertificate tst_bridgecertificate.cpp)
target_link_libraries(tst_bridgecertificate PRIVATE kspacemouse_bridge Qt6::Test)
add_test(NAME tst_bridgecertificate COMMAND tst_bridgecertificate)

add_executable(tst_bridgeserver tst_bridgeserver.cpp bridgetesthelpers.h)
target_link_libraries(tst_bridgeserver PRIVATE kspacemouse_bridge Qt6::Test)
add_test(NAME tst_bridgeserver COMMAND tst_bridgeserver)

add_executable(tst_bridgeservice tst_bridgeservice.cpp bridgetesthelpers.h)
target_link_libraries(tst_bridgeservice PRIVATE kspacemouse_daemoncore Qt6::Test)
add_test(NAME tst_bridgeservice COMMAND tst_bridgeservice)

add_executable(tst_commandtree tst_commandtree.cpp)
target_link_libraries(tst_commandtree PRIVATE kspacemouse_bridge Qt6::Test)
add_test(NAME tst_commandtree COMMAND tst_commandtree)

add_executable(tst_action tst_action.cpp)
target_link_libraries(tst_action PRIVATE kspacemouse_actions Qt6::Test)
add_test(NAME tst_action COMMAND tst_action)

add_executable(tst_radialgeometry tst_radialgeometry.cpp)
target_link_libraries(tst_radialgeometry PRIVATE kspacemouse_actions Qt6::Test)
add_test(NAME tst_radialgeometry COMMAND tst_radialgeometry)

add_executable(tst_joystickmapper tst_joystickmapper.cpp)
target_link_libraries(tst_joystickmapper PRIVATE kspacemouse_actions Qt6::Test)
add_test(NAME tst_joystickmapper COMMAND tst_joystickmapper)

add_executable(tst_joysticksender tst_joysticksender.cpp fakejoystick.h)
target_link_libraries(tst_joysticksender PRIVATE kspacemouse_actions Qt6::Test)
add_test(NAME tst_joysticksender COMMAND tst_joysticksender)

add_executable(tst_joystickservice tst_joystickservice.cpp fakejoystick.h)
target_link_libraries(tst_joystickservice PRIVATE fakespnavserver kspacemouse_daemoncore kspacemouse_actions Qt6::Test)
add_test(NAME tst_joystickservice COMMAND tst_joystickservice)

add_executable(tst_joystickprofile tst_joystickprofile.cpp fakejoystick.h)
target_link_libraries(tst_joystickprofile PRIVATE fakespnavserver kspacemouse_daemoncore kspacemouse_actions Qt6::Test)
add_test(NAME tst_joystickprofile COMMAND tst_joystickprofile)

add_executable(tst_joysticksettings tst_joysticksettings.cpp)
target_link_libraries(tst_joysticksettings PRIVATE kspacemouse_daemoncore kspacemouse_actions Qt6::Test)
add_test(NAME tst_joysticksettings COMMAND tst_joysticksettings)

add_executable(tst_joystickmanager tst_joystickmanager.cpp fakejoystick.h)
target_link_libraries(tst_joystickmanager PRIVATE kspacemouse_daemoncore kspacemouse_actions Qt6::Test)
add_test(NAME tst_joystickmanager COMMAND tst_joystickmanager)

add_executable(tst_radialmenu tst_radialmenu.cpp)
target_link_libraries(tst_radialmenu PRIVATE fakespnavserver kspacemouse_daemoncore kspacemouse_actions Qt6::Test)
add_test(NAME tst_radialmenu COMMAND tst_radialmenu)

add_executable(tst_actionengine tst_actionengine.cpp)
target_link_libraries(tst_actionengine PRIVATE fakespnavserver kspacemouse_daemoncore kspacemouse_actions Qt6::Test)
add_test(NAME tst_actionengine COMMAND tst_actionengine)

add_executable(tst_kwintracker tst_kwintracker.cpp)
target_link_libraries(tst_kwintracker PRIVATE kspacemouse_daemoncore Qt6::Test Qt6::DBus)
if(DBUS_RUN_SESSION)
    add_test(NAME tst_kwintracker COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:tst_kwintracker>)
else()
    add_test(NAME tst_kwintracker COMMAND tst_kwintracker)
endif()

find_package(Qt6 ${QT_MIN_VERSION} QUIET COMPONENTS Qml)
if(Qt6Qml_FOUND)
    add_executable(tst_trackerscript tst_trackerscript.cpp)
    target_link_libraries(tst_trackerscript PRIVATE Qt6::Test Qt6::Qml)
    target_compile_definitions(tst_trackerscript PRIVATE TRACKER_SCRIPT="${CMAKE_SOURCE_DIR}/data/kspacemouse-tracker.js")
    add_test(NAME tst_trackerscript COMMAND tst_trackerscript)
endif()

# Install into a scratch directory, check the layout and the systemd unit, then uninstall again.
add_test(NAME install_layout COMMAND ${CMAKE_COMMAND} -DBUILD_DIR=${CMAKE_BINARY_DIR} -DSTAGE=${CMAKE_BINARY_DIR}/stage-test
         -DPREFIX=${CMAKE_INSTALL_PREFIX} -P ${CMAKE_CURRENT_SOURCE_DIR}/check_install.cmake)

# Every packaging file must carry the project version, and packaging/debian.tar.xz must match packaging/debian/.
add_test(NAME packaging_consistency COMMAND sh ${CMAKE_SOURCE_DIR}/packaging/check-consistency.sh ${CMAKE_SOURCE_DIR})

add_executable(tst_radialoverlay tst_radialoverlay.cpp)
target_link_libraries(tst_radialoverlay PRIVATE fakespnavserver kspacemouse_overlay Qt6::Test Qt6::Gui)
add_test(NAME tst_radialoverlay COMMAND tst_radialoverlay)
set_tests_properties(tst_radialoverlay PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

add_executable(tst_radialspec tst_radialspec.cpp)
target_link_libraries(tst_radialspec PRIVATE kspacemouse_model Qt6::Test)
add_test(NAME tst_radialspec COMMAND tst_radialspec)

add_executable(tst_deviceinfo tst_deviceinfo.cpp)
target_link_libraries(tst_deviceinfo PRIVATE kspacemouse_core Qt6::Test)
add_test(NAME tst_deviceinfo COMMAND tst_deviceinfo)

# The daemon's command line must build cleanly: no duplicate-option warning, and --help still lists the options.
add_test(NAME daemon_help COMMAND kspacemouse-daemon --help)
set_tests_properties(daemon_help PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    FAIL_REGULAR_EXPRESSION "already added"
    PASS_REGULAR_EXPRESSION "--tracker-script")

# Stopping the daemon (SIGTERM, as systemd does) must not crash, with the web bridge listening.
add_test(NAME daemon_shutdown COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/daemon_shutdown.sh $<TARGET_FILE:kspacemouse-daemon>)
set_tests_properties(daemon_shutdown PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)
