// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "joysticksender.h"

#include <QByteArray>
#include <algorithm>
#include <linux/input-event-codes.h>

JoystickIdentity JoystickIdentity::sanitized() const
{
    JoystickIdentity out = *this;
    out.name = name.trimmed();
    if (out.name.isEmpty())
        out.name = JoystickIdentity().name;
    // Cut to what uinput holds, on a character boundary.
    while (out.name.toUtf8().size() > MaxNameBytes)
        out.name.chop(1);
    out.buttons = std::clamp(buttons, 1, MaxButtons);
    return out;
}

int joystickButtonCode(int index)
{
    if (index < 0 || index >= JoystickIdentity::MaxButtons)
        return -1;
    if (index < 16)
        return BTN_JOYSTICK + index; // BTN_TRIGGER .. BTN_DEAD
    return BTN_TRIGGER_HAPPY1 + (index - 16);
}
