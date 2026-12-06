# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-License-Identifier: BSD-3-Clause

add_executable(spnavprobe spnavprobe.cpp)
target_link_libraries(spnavprobe PRIVATE kspacemouse_core)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Quick)
add_executable(radialshot radialshot.cpp)
target_link_libraries(radialshot PRIVATE Qt6::Quick Qt6::Gui)
