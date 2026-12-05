// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "daemoncore.h"
#include "profileengine.h"

#include <QObject>
#include <QString>
#include <QTimer>
#include <array>
#include <optional>

/// Makes the active profile's motion overrides live in spacenavd, and puts the user's own settings
/// (the "base") back when the profile goes away. Nothing is persisted: spacenavd's config file is
/// never touched, so a crash or a restart simply returns to the base.
///
/// Edits made by someone else while a profile is active (the KCM, spnavcfg) change the base.
class ProfileApplier : public QObject
{
    Q_OBJECT
public:
    ProfileApplier(DaemonCore *core, ProfileEngine *engine, QObject *parent = nullptr);

    /// No writes or reads in flight and nothing waiting to be reconciled.
    bool isIdle() const { return !m_busy && !m_dirty; }
    /// Profile whose overrides are in effect right now, or empty.
    QString appliedProfileId() const { return m_applied; }

    /// While suspended the base is live and profile changes are only remembered. Used around the KCM's
    /// Save, so a profile's values are never written into spacenavd's config file. idle() follows.
    void setSuspended(bool on);
    bool isSuspended() const { return m_suspended; }

    /// While muted spacenavd's sensitivity is zero, so every other client (Blender, the bridge, a game) stands still, and
    /// whoever muted reads the puck from the raw axis events instead (the radial menu does). Unmuting puts back whatever
    /// the profile and the user's base say. \a limitMs > 0 unmutes by itself after that long, so a stuck caller can never
    /// leave the puck dead. The value to restore is kept in a file for as long as it is muted: a daemon that dies muted
    /// puts it back on its next start.
    void setMuted(bool on, int limitMs = 0);
    bool isMuted() const { return m_muted; }
    void setMarkerPath(const QString &path) { m_markerPath = path; }

    /// Stop applying profiles and restore the base; idle() is emitted once that is done.
    /// Used when the daemon quits, so spacenavd is left as we found it.
    void release();

Q_SIGNALS:
    void idle();
    void mutedChanged(bool muted);

private:
    struct Motion {
        float sensitivity = 1.0f;
        std::array<float, 6> axisSensitivity{1, 1, 1, 1, 1, 1};
        int invert = 0;
        bool swapYZ = false;
        bool operator==(const Motion &o) const
        {
            return sensitivity == o.sensitivity && axisSensitivity == o.axisSensitivity && invert == o.invert && swapYZ == o.swapYZ;
        }
    };

    static Motion motionOf(const SpnavConfig::Snapshot &s);
    static Motion overlay(Motion base, const Profile *p);
    static bool overrides(const Profile *p);
    void reconcile();
    void finish();
    void checkForExternalEdit();
    void forgetDaemon();
    void writeMarker(float sensitivity) const;
    void removeMarker() const;
    std::optional<float> readMarker() const;

    DaemonCore *m_core;
    ProfileEngine *m_engine;
    std::optional<Motion> m_base;     // the user's settings, as spacenavd had them when we first needed them
    std::optional<Motion> m_expected; // what we believe spacenavd holds now; unknown after a failed write
    QString m_applied;
    QString m_markerPath;
    QTimer m_muteLimit;
    bool m_muted = false, m_recover = true;
    int m_gen = 0;                    // bumped when the connection drops, so stale callbacks are ignored
    bool m_busy = false, m_dirty = false, m_released = false, m_suspended = false, m_checkExternal = false;
};
