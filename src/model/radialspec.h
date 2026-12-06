// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "action.h"

#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <optional>

/// The radial menu editor's view of an Action: a list of plain maps the QML can show and edit, and the way back.
///
/// A slice spec is {label, mode, text, mouse, direction, notches} with mode one of nothing, keys, click, scroll, run,
/// macro. \a text holds the key combination, the command or the macro; mouse is left|middle|right; direction is
/// up|down|left|right.
namespace RadialSpec {

/// One spec per drawn slice (4 or 8) of a Radial action; empty for any other action.
QVariantList slotSpecs(const Action &radial);

/// A Radial action from the specs. \a slotCount (4 or 8) is how many slices the editor shows: slices past it are
/// ignored. nullopt with \a problem set (naming the slice) when something is invalid or no slice does anything.
std::optional<Action> build(const QVariantList &specs, int slotCount, bool flick, QString *problem);

/// The same as a single map, for the pages: {slotCount, flick, slots}. Empty unless this is a Radial action.
QVariantMap describe(const Action &radial);

} // namespace RadialSpec
