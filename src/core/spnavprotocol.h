// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Wire constants of the spacenavd client protocol (v1). Mirrors libspnav's proto.h.
#pragma once
#include <QtGlobal>
#include <array>

namespace Spnav {

constexpr int MaxProtocolVersion = 1;
constexpr quint32 ReqTag = 0x7faa0000;
constexpr int PacketSize = 32; // 8 x int32

// Event packet types (first int32 of an event packet)
enum Uev : qint32 { UevMotion, UevPress, UevRelease, UevDev, UevCfg, UevRawAxis, UevRawButton, MaxUev };

enum Req : quint32 {
    SetName = 0x1000, SetSens, GetSens, SetEvMask, GetEvMask,
    DevName = 0x2000, DevPath, DevNAxes, DevNButtons, DevUsbId, DevType,
    ScfgSens = 0x3000, GcfgSens, ScfgSensAxis, GcfgSensAxis, ScfgDeadzone, GcfgDeadzone,
    ScfgInvert, GcfgInvert, ScfgAxisMap, GcfgAxisMap, ScfgBnMap, GcfgBnMap,
    ScfgBnAction, GcfgBnAction, ScfgKbMap, GcfgKbMap, ScfgSwapYZ, GcfgSwapYZ,
    ScfgLed, GcfgLed, ScfgGrab, GcfgGrab, ScfgSerDev, GcfgSerDev,
    ScfgRepeat, GcfgRepeat, ScfgSocket, GcfgSocket,
    CfgSave = 0x3ffe, CfgRestore, CfgReset,
    ChangeProto = 0x5500,
};

/// Bits for SetEvMask (spacenavd's EVMASK_*).
enum EvMask : qint32 { EvMotion = 0x01, EvButton = 0x02, EvDev = 0x04, EvCfg = 0x08, EvRawAxis = 0x10, EvRawButton = 0x20 };

constexpr int StrChunkSize = 24;
constexpr qint32 StrContBit = 0x10000;

using Packet = std::array<qint32, 8>; // [0]=type, [1..7]=data (response: data[6] = [7] = status)

} // namespace Spnav
