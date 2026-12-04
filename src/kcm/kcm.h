// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "daemoncore.h"
#include "daemonlink.h"
#include "profilesmodel.h"
#include "savecoordinator.h"
#include "settingsmodel.h"

#include <KQuickConfigModule>

class KSpaceMouseKCM : public KQuickConfigModule
{
    Q_OBJECT
    Q_PROPERTY(SettingsModel *settings READ settings CONSTANT)
    Q_PROPERTY(ProfilesModel *profiles READ profiles CONSTANT)
    Q_PROPERTY(DaemonLink *daemon READ daemon CONSTANT)
    /// Tab to open on: set KSPACEMOUSE_START_TAB (0-8) to open the module on a given tab; a debugging aid.
    Q_PROPERTY(int startTab READ startTab CONSTANT)
    /// The release this module belongs to, from its plugin metadata.
    Q_PROPERTY(QString version READ version CONSTANT)
public:
    KSpaceMouseKCM(QObject *parent, const KPluginMetaData &metaData);
    SettingsModel *settings() { return &m_model; }
    ProfilesModel *profiles() { return &m_profiles; }
    DaemonLink *daemon() { return &m_link; }
    int startTab() const { return qBound(0, qEnvironmentVariableIntValue("KSPACEMOUSE_START_TAB"), 8); }
    QString version() const { return m_version; }

    void load() override;
    void save() override;
    void defaults() override;

private:
    DaemonCore m_core;
    SettingsModel m_model;
    ProfilesModel m_profiles;
    DaemonLink m_link;
    SaveCoordinator m_save;
    QString m_version;
};
