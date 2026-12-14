// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "joystickservice.h"

#include <QSet>

JoystickService::JoystickService(DaemonCore *core, JoystickSender *sender, QObject *parent)
    : QObject(parent), m_core(core), m_sender(sender), m_buttonMap(identityButtonMap())
{
    connect(core, &DaemonCore::motion, this, [this](int x, int y, int z, int rx, int ry, int rz, int) { onMotion(x, y, z, rx, ry, rz); });
    connect(core, &DaemonCore::rawButton, this, &JoystickService::onRawButton);
    connect(core, &DaemonCore::pausedChanged, this, [this](bool paused) {
        if (paused) releaseAll();
    });
    connect(core, &DaemonCore::connectedChanged, this, [this](bool connected) {
        if (!connected) releaseAll();
    });
    connect(core, &DaemonCore::deviceInfoChanged, this, [this] {
        if (!m_core->hasDevice()) releaseAll();
    });
}

QHash<int, int> JoystickService::identityButtonMap()
{
    QHash<int, int> map;
    for (int i = 0; i < JoystickIdentity::MaxButtons; ++i)
        map.insert(i, i);
    return map;
}

JoystickService::~JoystickService()
{
    releaseAll();
}

bool JoystickService::ensureSender()
{
    const bool ok = m_sender->available();
    const QString error = ok ? QString() : m_sender->error();
    if (error != m_error) {
        m_error = error;
        Q_EMIT changed();
    }
    return ok;
}

void JoystickService::setEnabled(bool enabled)
{
    if (m_enabled == enabled) return;
    m_enabled = enabled;
    if (enabled) ensureSender(); // the device exists from now on, so a game started later finds it
    else releaseAll();
    Q_EMIT changed();
}

void JoystickService::refreshDevice()
{
    releaseAll();
    if (m_enabled) ensureSender();
}

void JoystickService::setMapping(const Joystick::Config &mapping)
{
    const Joystick::Config clean = Joystick::sanitize(mapping);
    m_mapping = clean;
    apply(); // a puck held during the change moves the stick to where the new mapping puts it
    Q_EMIT changed();
}

void JoystickService::setButtonMap(const QHash<int, int> &map)
{
    QHash<int, int> clean;
    for (auto it = map.cbegin(); it != map.cend(); ++it)
        if (it.key() >= 0 && it.value() >= 0 && it.value() < JoystickIdentity::MaxButtons)
            clean.insert(it.key(), it.value());
    if (clean == m_buttonMap) return;
    // A button held under the old mapping is let go: its release would no longer find the same joystick button.
    for (int joyButton : QSet<int>(m_held.cbegin(), m_held.cend()))
        m_sender->setButton(joyButton, false);
    m_held.clear();
    m_buttonMap = clean;
    Q_EMIT changed();
}

void JoystickService::onMotion(int x, int y, int z, int rx, int ry, int rz)
{
    m_puck = {x, y, z, rx, ry, rz};
    apply();
}

void JoystickService::apply()
{
    if (!m_enabled || !ensureSender()) return;
    m_sender->setAxes(Joystick::map(m_mapping, m_puck));
}

void JoystickService::onRawButton(int button, bool pressed)
{
    if (!pressed) { // a release always goes through
        const auto it = m_held.find(button);
        if (it == m_held.end()) return;
        const int joyButton = it.value();
        m_held.erase(it);
        for (int other : std::as_const(m_held)) // another device button still holds this joystick button
            if (other == joyButton) return;
        m_sender->setButton(joyButton, false);
        return;
    }
    if (!m_enabled || m_held.contains(button)) return;
    const auto it = m_buttonMap.constFind(button);
    if (it == m_buttonMap.constEnd() || !ensureSender()) return;
    m_held.insert(button, it.value());
    m_sender->setButton(it.value(), true);
}

void JoystickService::releaseAll()
{
    m_puck = {};
    m_held.clear();
    m_sender->reset();
}
