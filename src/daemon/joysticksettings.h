// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "joysticksender.h"

#include <QByteArray>
#include <QString>

/// The virtual joystick's global settings, kept in ~/.config/kspacemouse/joystick.json: the master switch (profiles
/// can turn the joystick on only while it is allowed) and how the device introduces itself. What each profile does with
/// the joystick lives in the profile.
struct JoystickSettings {
    static constexpr int FormatVersion = 1;

    bool allowed = true;
    JoystickIdentity identity;

    bool operator==(const JoystickSettings &o) const { return allowed == o.allowed && identity == o.identity; }

    static QString defaultPath();
    QByteArray toJson() const;
    /// Strict about the document (it must be a version-1 object), forgiving about its values: a field of the wrong type
    /// or out of range takes the default or is pulled into range. On failure \a out is the defaults.
    static bool fromJson(const QByteArray &json, JoystickSettings *out, QString *error = nullptr);
    /// A missing file is not an error (the defaults).
    static bool load(const QString &path, JoystickSettings *out, QString *error = nullptr);
    static bool save(const QString &path, const JoystickSettings &settings, QString *error = nullptr);
};
