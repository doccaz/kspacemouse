# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-License-Identifier: BSD-3-Clause

add_executable(spnavprobe spnavprobe.cpp)
target_link_libraries(spnavprobe PRIVATE kspacemouse_core)
