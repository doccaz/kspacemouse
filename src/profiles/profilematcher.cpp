// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "profilematcher.h"

#include <QRegularExpression>

static QString normalize(QString s)
{
    s = s.trimmed().toLower();
    if (s.endsWith(QLatin1String(".desktop"))) s.chop(8);
    return s;
}

static bool listContains(const QStringList &rules, const QString &value)
{
    const QString v = normalize(value);
    if (v.isEmpty()) return false;
    for (const QString &r : rules) {
        const QString n = normalize(r);
        if (!n.isEmpty() && n == v) return true;
    }
    return false;
}

static bool matches(const Profile &p, const WindowInfo &w)
{
    if (listContains(p.appIds, w.appId) || listContains(p.classes, w.windowClass)) return true;
    if (!p.titleRegex.isEmpty()) {
        const QRegularExpression re(p.titleRegex);
        if (re.isValid() && re.match(w.title).hasMatch()) return true;
    }
    return false;
}

QString matchProfile(const ProfileSet &set, const WindowInfo &window)
{
    for (const Profile &p : set.profiles)
        if (matches(p, window)) return p.id;
    for (const Profile &p : set.profiles)
        if (!set.defaultId.isEmpty() && p.id == set.defaultId) return p.id;
    return {};
}
