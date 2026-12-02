// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "daemoncore.h"
#include "settingsmodel.h"

#include <KQuickConfigModule>

class KSpaceMouseKCM : public KQuickConfigModule
{
    Q_OBJECT
    Q_PROPERTY(SettingsModel *settings READ settings CONSTANT)
public:
    KSpaceMouseKCM(QObject *parent, const KPluginMetaData &metaData);
    SettingsModel *settings() { return &m_model; }

    void load() override;
    void save() override;
    void defaults() override;

private:
    DaemonCore m_core;
    SettingsModel m_model;
};
