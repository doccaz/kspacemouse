// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QList>
#include <QString>
#include <QStringList>
#include <array>

/// A starting point for a profile of a well-known application: how to recognise its window and the motion tuning the
/// Windows driver ships for it. Axis order is the one spacenavd uses (x, y, z, rx, ry, rz).
struct ProfileTemplate {
    QString name;
    QStringList appIds;
    QStringList classes;
    std::array<double, 6> axisSensitivity;
};

/// Blender, and the 3D-printing slicers (which pan far harder than they zoom). The multipliers are the ratios in the
/// Windows driver's own profiles, relative to the other axes, so they are a starting point to adjust by feel.
const QList<ProfileTemplate> &profileTemplates();
