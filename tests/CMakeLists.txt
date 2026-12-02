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
target_link_libraries(tst_daemondbus PRIVATE fakespnavserver kspacemouse_daemoncore Qt6::Test Qt6::DBus)
find_program(DBUS_RUN_SESSION dbus-run-session)
if(DBUS_RUN_SESSION)
    add_test(NAME tst_daemondbus COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:tst_daemondbus>)
else()
    add_test(NAME tst_daemondbus COMMAND tst_daemondbus)
endif()

add_executable(tst_settingsmodel tst_settingsmodel.cpp)
target_link_libraries(tst_settingsmodel PRIVATE fakespnavserver kspacemouse_model Qt6::Test)
add_test(NAME tst_settingsmodel COMMAND tst_settingsmodel)
