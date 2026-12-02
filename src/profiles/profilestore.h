// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "profile.h"

#include <QByteArray>

namespace ProfileStore {
constexpr int FormatVersion = 1;
QByteArray toJson(const ProfileSet &set);
/// Checks ids are present and unique; sets \a error otherwise.
bool validate(const ProfileSet &set, QString *error);
/// Parses a profiles document. On failure returns false and sets \a error; \a out is left empty.
bool fromJson(const QByteArray &json, ProfileSet *out, QString *error);
/// A missing file is not an error (empty set). Malformed content is.
bool load(const QString &path, ProfileSet *out, QString *error);
/// Atomic: writes to a temporary file and renames it over \a path.
bool save(const QString &path, const ProfileSet &set, QString *error);
}
