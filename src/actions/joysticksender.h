// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "joystickmapper.h"

#include <QString>
#include <QtGlobal>

/// How the virtual joystick introduces itself. SDL (and so most games and Steam Input) looks the vendor and product
/// up in its database: an unknown device is treated as a gamepad, whose two trigger axes only go one way, so the
/// default is a real joystick's id (a Logitech Attack 3) to get plain stick axes.
struct JoystickIdentity {
    QString name = QStringLiteral("Logitech Attack 3");
    quint16 vendor = 0x046d;
    quint16 product = 0xc214;
    quint16 version = 0x0100;
    int buttons = 12; ///< how many joystick buttons it has, 1..MaxButtons

    static constexpr int MaxButtons = 32;
    static constexpr int MaxNameBytes = 79; ///< what uinput holds (80 with the terminator)

    /// The same with a usable name (never empty, cut to what uinput can hold) and a button count in range.
    JoystickIdentity sanitized() const;
    bool operator==(const JoystickIdentity &o) const
    {
        return name == o.name && vendor == o.vendor && product == o.product && version == o.version && buttons == o.buttons;
    }
};

/// The evdev code of joystick button \a index (0-based): BTN_TRIGGER, BTN_THUMB, ... BTN_DEAD for the first 16, then
/// BTN_TRIGGER_HAPPY1 and up. -1 for an index that is out of 0..MaxButtons-1. The order is what SDL numbers buttons by.
int joystickButtonCode(int index);

/// Where the joystick's state becomes events. The real one writes to uinput; tests use a fake that records the calls.
class JoystickSender
{
public:
    virtual ~JoystickSender() = default;
    /// Can events be sent right now? (The real sender creates its device lazily and reports why it cannot.)
    virtual bool available() = 0;
    virtual QString error() const = 0;
    /// The positions of all six axes, -Joystick::Range..Range. Only the ones that changed become events.
    virtual void setAxes(const Joystick::Axes &axes) = 0;
    /// Press or release joystick button \a index (0-based). An index the identity does not have is ignored.
    virtual void setButton(int index, bool pressed) = 0;
    /// Every axis to zero and every pressed button released, so nothing stays held.
    virtual void reset() = 0;
    /// Takes on a new identity (name, ids, button count). The device is let go of first, so nothing stays held, and made
    /// again on the next use under the new identity.
    virtual void setIdentity(const JoystickIdentity &identity) = 0;
    /// Removes the device now (it comes back on the next use).
    virtual void destroy() = 0;
};
