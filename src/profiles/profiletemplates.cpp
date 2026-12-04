// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "profiletemplates.h"

const QList<ProfileTemplate> &profileTemplates()
{
    static const QList<ProfileTemplate> templates{
        {QStringLiteral("Blender"),
         {QStringLiteral("org.blender.Blender"), QStringLiteral("blender")},
         {QStringLiteral("blender")},
         {1.0, 1.0, 1.0, 0.69, 0.69, 0.69}}, // the driver only damps rotation
        {QStringLiteral("Bambu Studio"),
         {QStringLiteral("bambu-studio"), QStringLiteral("com.bambulab.BambuStudio")},
         {QStringLiteral("bambu-studio"), QStringLiteral("bambustudio")},
         {1.0, 1.0, 0.13, 1.0, 1.0, 1.0}}, // zoom (push and pull) about 4:30 of the pan
        {QStringLiteral("OrcaSlicer"),
         {QStringLiteral("orca-slicer"), QStringLiteral("com.orcaslicer.OrcaSlicer"), QStringLiteral("io.github.softfever.orcaslicer")},
         {QStringLiteral("orca-slicer"), QStringLiteral("orcaslicer")},
         {1.0, 1.0, 0.13, 1.0, 1.0, 1.0}}, // the driver's OrcaSlicer and Bambu Studio profiles are the same
        {QStringLiteral("PrusaSlicer"),
         {QStringLiteral("org.prusa3d.PrusaSlicer"), QStringLiteral("prusa-slicer")},
         {QStringLiteral("prusa-slicer"), QStringLiteral("prusaslicer")},
         {1.0, 1.0, 0.26, 1.0, 1.0, 1.0}}, // about 4:15.5
    };
    return templates;
}
