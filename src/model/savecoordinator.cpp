// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "savecoordinator.h"

#include <QTimer>

SaveCoordinator::SaveCoordinator(SettingsModel *settings, ProfilesModel *profiles, DaemonLink *link, QObject *parent)
    : QObject(parent), m_settings(settings), m_profiles(profiles), m_link(link)
{
    auto changed = [this] {
        const bool n = needsSave();
        if (n != m_lastNeeds) { m_lastNeeds = n; Q_EMIT needsSaveChanged(); }
    };
    connect(settings, &SettingsModel::needsSaveChanged, this, changed);
    connect(profiles, &ProfilesModel::dirtyChanged, this, changed);
    m_lastNeeds = needsSave();
}

void SaveCoordinator::finish(bool ok, const QString &message)
{
    m_busy = false;
    Q_EMIT busyChanged();
    Q_EMIT done(ok, message);
}

void SaveCoordinator::save()
{
    if (m_busy) return;
    m_busy = true;
    Q_EMIT busyChanged();

    if (m_profiles->isDirty() && !m_profiles->save()) {
        // Do not touch the device settings: let the user fix the profile and try again.
        const QString err = m_profiles->lastError();
        QTimer::singleShot(0, this, [this, err] { finish(false, err); });
        return;
    }
    if (!m_settings->needsSave()) {
        QTimer::singleShot(0, this, [this] { finish(true, QString()); });
        return;
    }
    saveDeviceSettings();
}

void SaveCoordinator::saveDeviceSettings()
{
    // Put the user's own settings live while spacenavd writes its file. If there is no daemon the
    // callback says so and there is nothing to resume.
    m_link->suspendProfiles(true, [this](bool suspended) {
        auto *conn = new QMetaObject::Connection;
        *conn = connect(m_settings, &SettingsModel::finished, this, [this, conn, suspended](bool ok, const QString &message) {
            QObject::disconnect(*conn);
            delete conn;
            if (!suspended) { finish(ok, message); return; }
            // Resume whatever happened; report only once profiles are back.
            m_link->suspendProfiles(false, [this, ok, message](bool) { finish(ok, message); });
        });
        m_settings->save();
    });
}
