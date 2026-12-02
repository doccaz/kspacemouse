// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "daemonlink.h"
#include "profilesmodel.h"
#include "settingsmodel.h"

#include <QObject>

/// What the KCM's Apply does. The profiles file is written first; the device settings are then saved
/// by spacenavd with profiles suspended, so a profile's values can never end up in its config file,
/// and profiles are always put back afterwards, even if the save fails.
class SaveCoordinator : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool needsSave READ needsSave NOTIFY needsSaveChanged)
    Q_PROPERTY(bool busy READ isBusy NOTIFY busyChanged)
public:
    SaveCoordinator(SettingsModel *settings, ProfilesModel *profiles, DaemonLink *link, QObject *parent = nullptr);

    bool needsSave() const { return m_settings->needsSave() || m_profiles->isDirty(); }
    bool isBusy() const { return m_busy; }

    Q_INVOKABLE void save(); ///< ignored while a save is running; emits done()

Q_SIGNALS:
    void needsSaveChanged();
    void busyChanged();
    void done(bool ok, const QString &message);

private:
    void finish(bool ok, const QString &message);
    void saveDeviceSettings();

    SettingsModel *m_settings;
    ProfilesModel *m_profiles;
    DaemonLink *m_link;
    bool m_busy = false;
    bool m_lastNeeds = false;
};
