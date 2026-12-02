// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "profile.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>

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

    /// Follow changes to the store file made by other processes (the KCM writes it); reload() is
    /// debounced, keeps the current set if the file is bad, and announces nothing if nothing changed.
    void setWatching(bool on);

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
    void armWatcher();

    QString m_path;
    QString m_error;
    ProfileSet m_set;
    WindowInfo m_window;
    QString m_active;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    bool m_watching = false;
};
