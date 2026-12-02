// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "profile.h"

#include <QObject>

/// Owns the profile set and decides which profile is active for the focused window.
class ProfileEngine : public QObject
{
    Q_OBJECT
public:
    explicit ProfileEngine(QObject *parent = nullptr);

    void setStorePath(const QString &path) { m_path = path; }
    static QString defaultStorePath(); ///< $XDG_CONFIG_HOME/kspacemouse/profiles.json

    bool reload();                         ///< re-read the store; keeps the current set on failure
    bool setProfiles(const ProfileSet &s); ///< validate, persist, then adopt; keeps the current set on failure
    const ProfileSet &profiles() const { return m_set; }
    QString lastError() const { return m_error; }

    void setActiveWindow(const WindowInfo &w);
    WindowInfo activeWindow() const { return m_window; }
    QString activeProfileId() const { return m_active; }
    const Profile *activeProfile() const;

Q_SIGNALS:
    void activeProfileChanged(const QString &id);
    void activeWindowChanged(const WindowInfo &window);
    void profilesChanged();

private:
    void reevaluate();

    QString m_path;
    QString m_error;
    ProfileSet m_set;
    WindowInfo m_window;
    QString m_active;
};
