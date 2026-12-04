// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "kcm.h"

#include <KPluginFactory>
#include <QCoreApplication>
#include <QGuiApplication>

K_PLUGIN_CLASS_WITH_JSON(KSpaceMouseKCM, "kcm_kspacemouse.json")

KSpaceMouseKCM::KSpaceMouseKCM(QObject *parent, const KPluginMetaData &metaData)
    : KQuickConfigModule(parent, metaData)
    , m_model(&m_core)
    , m_save(&m_model, &m_profiles, &m_link)
    , m_version(metaData.version())
{
    setButtons(Apply | Default);
    // Settings live in spacenavd, so a KCM never "represents defaults" in the KConfig sense.
    setRepresentsDefaults(false);
    connect(&m_save, &SaveCoordinator::needsSaveChanged, this, [this] { setNeedsSave(m_save.needsSave()); });
    connect(&m_save, &SaveCoordinator::done, this, [this](bool ok, const QString &message) {
        if (!ok && !message.isEmpty()) qWarning("kspacemouse: could not save: %s", qPrintable(message));
    });
    // The host window is never a valid "pick this window" answer.
    // kcmshell6 names its window after the module (observed: app id "kcm_kspacemouse").
    m_link.setOwnIds({metaData.pluginId(), QStringLiteral("org.kde.kcmshell6"), QStringLiteral("kcmshell6"), QStringLiteral("org.kde.systemsettings"),
                      QStringLiteral("systemsettings"), QGuiApplication::desktopFileName(), QCoreApplication::applicationName()});
    m_profiles.load();
    m_link.start();
    m_core.start();
}

void KSpaceMouseKCM::load()
{
    m_profiles.revert();
    // Before the daemon connection is up there is nothing to read; the model loads by itself once
    // it connects, so asking now would only produce a spurious "not running" error.
    if (m_core.isConnected()) m_model.revert();
}
void KSpaceMouseKCM::save() { m_save.save(); }
void KSpaceMouseKCM::defaults() { m_model.resetToDefaults(); }

#include "kcm.moc"
