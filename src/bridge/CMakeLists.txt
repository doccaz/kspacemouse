# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-License-Identifier: BSD-3-Clause

# The web bridge: the protocol 3Dconnexion's browser clients (Onshape, ...) speak to a local 3D mouse service.
# Qt Core only; the WebSocket and TLS transport lives on top of this.
add_library(kspacemouse_bridge STATIC
    wamptransport.h
    wamp.h wamp.cpp
    wampsession.h wampsession.cpp
    viewmath.h viewmath.cpp
    commandtree.h commandtree.cpp
    bridgecontroller.h bridgecontroller.cpp
    bridgecertificate.h bridgecertificate.cpp
    websockettransport.h bridgeserver.h bridgeserver.cpp)
target_include_directories(kspacemouse_bridge PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kspacemouse_bridge PUBLIC Qt6::Core Qt6::Network Qt6::WebSockets)
set_target_properties(kspacemouse_bridge PROPERTIES POSITION_INDEPENDENT_CODE ON)
