// SPDX-License-Identifier: GPL-3.0-or-later
#include "profileengine.h"
#include "profilematcher.h"
#include "profilestore.h"

#include <QDir>
#include <QStandardPaths>

ProfileEngine::ProfileEngine(QObject *parent) : QObject(parent) {}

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
