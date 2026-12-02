// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "profile.h"

/// Returns the id of the profile that applies to \a window, or an empty string for none.
/// A profile matches if any of its appIds or classes equals the window's (case-insensitive,
/// ".desktop" suffix ignored) or its title regex matches. Profiles with no rules never match.
QString matchProfile(const ProfileSet &set, const WindowInfo &window);
