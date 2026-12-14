// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "joystickprofilebinder.h"
#include "joysticksettings.h"
#include "joystickservice.h"

#include <QObject>
#include <QString>

/// The daemon's virtual joystick as one thing: the service that feeds it, the binder that lets profiles switch it on,
/// and the global settings (the master switch and the device's identity) remembered in joystick.json. Settings take
/// effect at once and are saved at once; nothing is created until a profile turns the joystick on.
class JoystickManager : public QObject
{
    Q_OBJECT
public:
    JoystickManager(DaemonCore *core, ProfileEngine *engine, JoystickSender *sender, QObject *parent = nullptr);

    void setSettingsPath(const QString &path) { m_path = path; }
    /// Read the settings and apply them (a bad file leaves the defaults and is reported by error()). Nothing is made until
    /// this has run: a profile that is active from the start gets its device only under the saved identity.
    void load();

    JoystickService *service() { return &m_service; }

    /// The master switch. Off, no profile can turn the joystick on and the device is removed.
    bool allowed() const { return m_settings.allowed; }
    bool setAllowed(bool allowed);
    /// How the device introduces itself (sanitised). The device is made again under the new identity.
    const JoystickIdentity &identity() const { return m_settings.identity; }
    bool setIdentity(const JoystickIdentity &identity);

    /// Is the joystick on right now (allowed, and a profile that enables it is active)?
    bool active() const { return m_service.enabled(); }
    /// What is wrong, if anything: the device cannot be made, or the settings cannot be read or saved.
    QString error() const;

Q_SIGNALS:
    void changed();

private:
    bool save();

    JoystickSender *m_sender;
    JoystickService m_service;
    JoystickProfileBinder m_binder;
    JoystickSettings m_settings;
    QString m_path;
    QString m_settingsError;
};
