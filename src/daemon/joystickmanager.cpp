// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "joystickmanager.h"

JoystickManager::JoystickManager(DaemonCore *core, ProfileEngine *engine, JoystickSender *sender, QObject *parent)
    : QObject(parent), m_sender(sender), m_service(core, sender), m_binder(engine, &m_service, nullptr, false), m_path(JoystickSettings::defaultPath())
{
    connect(&m_service, &JoystickService::changed, this, &JoystickManager::changed);
}

QString JoystickManager::error() const
{
    return m_service.error().isEmpty() ? m_settingsError : m_service.error();
}

void JoystickManager::load()
{
    JoystickSettings s;
    QString err;
    if (!JoystickSettings::load(m_path, &s, &err)) m_settingsError = err;
    else m_settingsError.clear();
    m_settings = s;
    m_sender->setIdentity(m_settings.identity); // the device itself is only made when a profile turns the joystick on
    m_binder.setAllowed(m_settings.allowed);
    if (!m_settings.allowed) m_sender->destroy(); // also for a device that exists from before this load
    Q_EMIT changed();
}

bool JoystickManager::save()
{
    QString err;
    const bool ok = JoystickSettings::save(m_path, m_settings, &err);
    m_settingsError = ok ? QString() : err;
    return ok;
}

bool JoystickManager::setAllowed(bool allowed)
{
    if (m_settings.allowed == allowed) return true;
    m_settings.allowed = allowed;
    const bool saved = save();
    m_binder.setAllowed(allowed); // off: the joystick is let go first
    if (!allowed) m_sender->destroy();
    Q_EMIT changed();
    return saved;
}

bool JoystickManager::setIdentity(const JoystickIdentity &identity)
{
    const JoystickIdentity clean = identity.sanitized();
    if (m_settings.identity == clean) return true;
    m_settings.identity = clean;
    const bool saved = save();
    m_sender->setIdentity(clean);
    m_service.refreshDevice();
    Q_EMIT changed();
    return saved;
}
