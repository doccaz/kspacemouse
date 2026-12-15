// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "joysticksender.h"

/// A JoystickSender backed by a virtual joystick made through /dev/uinput: six absolute axes (ABS_X..ABS_RZ, +-350,
/// flat 5, as spacenavd's own scale), joystick buttons, and the configured name and ids. Created on first use and
/// destroyed with the object, so users who never turn the mode on never get the device. Needs write access to
/// /dev/uinput (a udev rule when packaged; an ACL on a development machine).
class UInputJoystick : public JoystickSender
{
public:
    explicit UInputJoystick(const JoystickIdentity &identity = {});
    ~UInputJoystick() override;
    bool available() override;
    QString error() const override { return m_error; }
    void setAxes(const Joystick::Axes &axes) override;
    void setButton(int index, bool pressed) override;
    void reset() override;
    void setIdentity(const JoystickIdentity &identity) override;
    void destroy() override;
    const JoystickIdentity &identity() const { return m_identity; }

private:
    bool open();
    bool write(const void *events, int count);
    JoystickIdentity m_identity;
    int m_fd = -1;
    bool m_tried = false;
    QString m_error;
    Joystick::Axes m_axes{};
    quint32 m_buttons = 0; ///< bit i set while button i is held
};
