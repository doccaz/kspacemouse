// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "daemoncore.h"
#include "joysticksender.h"

#include <QHash>
#include <QObject>

/// Feeds the virtual joystick from the puck: motion (after spacenavd's own sensitivity and dead zone) goes through the
/// JoystickMapper to the sender's six axes, and the buttons it maps become joystick buttons. Off until enabled.
///
/// Nothing is left held. Every axis goes back to zero and every button is released when the mode is switched off, the
/// daemon pauses, spacenavd drops, the device goes away, a button mapping changes under a held button, and when the
/// service is destroyed. While enabled the device exists even at rest, so a game started later finds it.
class JoystickService : public QObject
{
    Q_OBJECT
public:
    JoystickService(DaemonCore *core, JoystickSender *sender, QObject *parent = nullptr);
    ~JoystickService() override;

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);

    const Joystick::Config &mapping() const { return m_mapping; }
    /// How the puck's axes map to the joystick's. Sanitised; takes effect at once, also under a held puck.
    void setMapping(const Joystick::Config &mapping);

    /// Which device button is which joystick button (device button -> 0-based joystick button). The default is the
    /// identity for buttons 0..31. Buttons that are not in it are left to the button actions.
    const QHash<int, int> &buttonMap() const { return m_buttonMap; }
    /// Every device button 0..31 as the same joystick button.
    static QHash<int, int> identityButtonMap();
    void setButtonMap(const QHash<int, int> &map);

    /// Is this device button a joystick button right now? (The action engine leaves such buttons alone.)
    bool ownsButton(int deviceButton) const { return m_enabled && m_buttonMap.contains(deviceButton); }

    /// After the sender's device was replaced (a new identity): let go of everything and, while enabled, make the new
    /// device at once so a game started later finds it.
    void refreshDevice();

    /// Why the joystick cannot be fed (empty when it can, or when nothing has been tried yet).
    QString error() const { return m_error; }

Q_SIGNALS:
    void changed();

private:
    void onMotion(int x, int y, int z, int rx, int ry, int rz);
    void onRawButton(int button, bool pressed);
    void apply();
    void releaseAll();
    bool ensureSender();

    DaemonCore *m_core;
    JoystickSender *m_sender;
    Joystick::Config m_mapping;
    QHash<int, int> m_buttonMap;
    QHash<int, int> m_held; ///< device button -> joystick button, while pressed
    Joystick::Axes m_puck{};
    QString m_error;
    bool m_enabled = false;
};
