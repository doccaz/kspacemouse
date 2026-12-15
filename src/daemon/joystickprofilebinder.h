// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "joystickservice.h"
#include "profileengine.h"

#include <QObject>

/// Puts the active profile's `joystick` block into the JoystickService: the mode is on only while a profile that
/// enables it is active (and the binder is allowed), with that profile's axis mapping and button map, or the
/// defaults when it has none. With no active profile the mode is off and the defaults are back.
class JoystickProfileBinder : public QObject
{
    Q_OBJECT
public:
    /// \a allowed is the master switch's starting value; the manager starts it off until the saved settings are read.
    JoystickProfileBinder(ProfileEngine *engine, JoystickService *service, QObject *parent = nullptr, bool allowed = true);

    /// The master switch: while false no profile can turn the joystick on. On by default.
    bool allowed() const { return m_allowed; }
    void setAllowed(bool allowed);

    /// Reads the engine's active profile again (it also happens on every change of the active profile or the profile set).
    void apply();

private:
    ProfileEngine *m_engine;
    JoystickService *m_service;
    bool m_allowed = true;
};
