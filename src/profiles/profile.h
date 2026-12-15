// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "action.h"
#include "joystickmapper.h"

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <array>
#include <optional>

/// What KWin tells us about the focused window.
struct WindowInfo {
    QString appId;       // desktop file name, e.g. "org.blender.Blender"
    QString windowClass; // resource class, e.g. "blender"
    QString title;
    bool operator==(const WindowInfo &o) const { return appId == o.appId && windowClass == o.windowClass && title == o.title; }
};

/// Motion settings a profile may override on top of the daemon's base configuration.
struct MotionOverrides {
    std::optional<double> sensitivity;
    std::optional<std::array<double, 6>> axisSensitivity;
    std::optional<std::array<bool, 6>> invert;
    std::optional<bool> swapYZ;
    bool operator==(const MotionOverrides &o) const
    {
        return sensitivity == o.sensitivity && axisSensitivity == o.axisSensitivity && invert == o.invert && swapYZ == o.swapYZ;
    }
};

/// What a profile changes about how a web CAD page moves (the bridge only; spacenavd never sees these).
struct BridgeOverrides {
    std::optional<double> deadZone; ///< raw units, subtractive
    std::optional<double> curve;    ///< 1 = linear
    bool isEmpty() const { return !deadZone && !curve; }
    bool operator==(const BridgeOverrides &o) const { return deadZone == o.deadZone && curve == o.curve; }
};

/// What a profile does with the virtual joystick: the mode is on only while a profile that enables it is active. The
/// mapping and the button map are optional; without them the joystick's own defaults (every axis and button as it is) apply.
struct JoystickOverrides {
    bool enabled = false;
    std::optional<Joystick::Config> mapping;
    std::optional<QHash<int, int>> buttons; ///< device button -> joystick button
    bool isEmpty() const { return !enabled && !mapping && !buttons; }
    bool operator==(const JoystickOverrides &o) const { return enabled == o.enabled && mapping == o.mapping && buttons == o.buttons; }
};

struct Profile {
    QString id;   // stable identifier (file/D-Bus friendly)
    QString name; // display name
    QStringList appIds;
    QStringList classes;
    QString titleRegex;
    MotionOverrides motion;
    BridgeOverrides bridge; ///< dead zone and curve for the web bridge while this profile is active (optional)
    ButtonOverrides buttons; ///< what the buttons do while this profile is active (optional)
    JoystickOverrides joystick; ///< the virtual joystick while this profile is active (optional)
    bool operator==(const Profile &o) const
    {
        return id == o.id && name == o.name && appIds == o.appIds && classes == o.classes && titleRegex == o.titleRegex
            && motion == o.motion && bridge == o.bridge && buttons == o.buttons && joystick == o.joystick;
    }
};

struct ProfileSet {
    QList<Profile> profiles; // evaluated in order, first match wins
    QString defaultId;       // used when nothing matches; empty = no profile
    bool operator==(const ProfileSet &o) const { return profiles == o.profiles && defaultId == o.defaultId; }
};
