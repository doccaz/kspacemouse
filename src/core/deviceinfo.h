// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <QString>

/// What can be told about a device from its USB id and the kernel's view of it. Nothing here talks to the device.
namespace DeviceInfo {

/// "3Dconnexion SpaceMouse Wireless Bluetooth Edition" for 256f:c63a; empty for an id that is not in the table (taken from
/// the vendor driver's device list).
QString modelName(quint16 vendor, quint16 product);

/// "256f:c63a" (lower case, four digits each); empty when either is zero.
QString usbIdText(quint16 vendor, quint16 product);

/// The kernel's HID version of an input device ("0111"), the closest thing to a firmware number, though it is not
/// guaranteed to be one. \a devPath is what spacenavd reports ("/dev/input/event30"); \a sysRoot is where the input class
/// lives. Empty when it cannot be read or the path is not an input event node.
QString hidVersion(const QString &devPath, const QString &sysRoot = QStringLiteral("/sys/class/input"));

} // namespace DeviceInfo
