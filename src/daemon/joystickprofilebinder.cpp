// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "joystickprofilebinder.h"

JoystickProfileBinder::JoystickProfileBinder(ProfileEngine *engine, JoystickService *service, QObject *parent, bool allowed)
    : QObject(parent), m_engine(engine), m_service(service), m_allowed(allowed)
{
    connect(engine, &ProfileEngine::activeProfileChanged, this, &JoystickProfileBinder::apply);
    connect(engine, &ProfileEngine::profilesChanged, this, &JoystickProfileBinder::apply);
    apply();
}

void JoystickProfileBinder::setAllowed(bool allowed)
{
    if (m_allowed == allowed) return;
    m_allowed = allowed;
    apply();
}

void JoystickProfileBinder::apply()
{
    const Profile *profile = m_engine->activeProfile();
    const JoystickOverrides *j = profile ? &profile->joystick : nullptr;
    const bool enable = m_allowed && j && j->enabled;
    if (!enable) m_service->setEnabled(false); // let go before the mapping changes under a held stick
    m_service->setMapping(j && j->mapping ? *j->mapping : Joystick::Config());
    m_service->setButtonMap(j && j->buttons ? *j->buttons : JoystickService::identityButtonMap());
    if (enable) m_service->setEnabled(true);
}
