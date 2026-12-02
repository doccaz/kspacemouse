// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "profileengine.h"
#include "profilematcher.h"
#include "profilestore.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

ProfileEngine::ProfileEngine(QObject *parent) : QObject(parent)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(100); // an atomic save fires several notifications
    connect(&m_debounce, &QTimer::timeout, this, [this] {
        reload();
        armWatcher(); // the rename replaced the file: watch the new one
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
}

void ProfileEngine::armWatcher()
{
    if (!m_watching) return;
    const QString dir = QFileInfo(m_path).absolutePath();
    QDir().mkpath(dir);
    if (!m_watcher.directories().contains(dir)) m_watcher.addPath(dir);
    if (QFileInfo::exists(m_path) && !m_watcher.files().contains(m_path)) m_watcher.addPath(m_path);
}

void ProfileEngine::setWatching(bool on)
{
    m_watching = on;
    if (!on) {
        if (!m_watcher.files().isEmpty()) m_watcher.removePaths(m_watcher.files());
        if (!m_watcher.directories().isEmpty()) m_watcher.removePaths(m_watcher.directories());
        return;
    }
    armWatcher();
}

QString ProfileEngine::defaultStorePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/kspacemouse/profiles.json");
}

const Profile *ProfileEngine::activeProfile() const
{
    for (const Profile &p : m_set.profiles)
        if (p.id == m_active) return &p;
    return nullptr;
}

void ProfileEngine::reevaluate()
{
    const QString id = matchProfile(m_set, m_window);
    if (id == m_active) return;
    m_active = id;
    Q_EMIT activeProfileChanged(id);
}

bool ProfileEngine::reload()
{
    ProfileSet s;
    QString err;
    if (!ProfileStore::load(m_path, &s, &err)) {
        m_error = err;
        return false;
    }
    m_error.clear();
    const bool changed = !(s == m_set);
    m_set = s;
    if (changed) Q_EMIT profilesChanged();
    reevaluate();
    return true;
}

bool ProfileEngine::setProfiles(const ProfileSet &s)
{
    QString err;
    if (!ProfileStore::validate(s, &err) || !ProfileStore::save(m_path, s, &err)) {
        m_error = err;
        return false;
    }
    m_error.clear();
    m_set = s;
    Q_EMIT profilesChanged();
    reevaluate();
    return true;
}

void ProfileEngine::setActiveWindow(const WindowInfo &w)
{
    const bool changed = !(m_window == w);
    m_window = w;
    if (changed) Q_EMIT activeWindowChanged(w);
    reevaluate();
}
