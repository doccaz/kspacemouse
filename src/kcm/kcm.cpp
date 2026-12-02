// SPDX-License-Identifier: GPL-3.0-or-later
#include "kcm.h"

#include <KPluginFactory>

K_PLUGIN_CLASS_WITH_JSON(KSpaceMouseKCM, "kcm_kspacemouse.json")

KSpaceMouseKCM::KSpaceMouseKCM(QObject *parent, const KPluginMetaData &metaData)
    : KQuickConfigModule(parent, metaData)
    , m_model(&m_core)
{
    setButtons(Apply | Default);
    // Settings live in spacenavd, so a KCM never "represents defaults" in the KConfig sense.
    setRepresentsDefaults(false);
    connect(&m_model, &SettingsModel::needsSaveChanged, this, [this] { setNeedsSave(m_model.needsSave()); });
    m_core.start();
}

void KSpaceMouseKCM::load() { m_model.revert(); }
void KSpaceMouseKCM::save() { m_model.save(); }
void KSpaceMouseKCM::defaults() { m_model.resetToDefaults(); }

#include "kcm.moc"
