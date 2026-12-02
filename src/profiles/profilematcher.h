// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "profile.h"

/// Returns the id of the profile that applies to \a window, or an empty string for none.
/// A profile matches if any of its appIds or classes equals the window's (case-insensitive,
/// ".desktop" suffix ignored) or its title regex matches. Profiles with no rules never match.
QString matchProfile(const ProfileSet &set, const WindowInfo &window);
