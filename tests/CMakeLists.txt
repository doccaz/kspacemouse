add_library(fakespnavserver STATIC fakespnavserver.h fakespnavserver.cpp)
target_include_directories(fakespnavserver PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(fakespnavserver PUBLIC kspacemouse_core Qt6::Network)

add_executable(tst_spnavclient tst_spnavclient.cpp)
target_link_libraries(tst_spnavclient PRIVATE fakespnavserver Qt6::Test)
add_test(NAME tst_spnavclient COMMAND tst_spnavclient)

add_executable(tst_spnavconfig tst_spnavconfig.cpp)
target_link_libraries(tst_spnavconfig PRIVATE fakespnavserver Qt6::Test)
add_test(NAME tst_spnavconfig COMMAND tst_spnavconfig)
