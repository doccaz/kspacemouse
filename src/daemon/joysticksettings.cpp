// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "joysticksettings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

QString JoystickSettings::defaultPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/kspacemouse/joystick.json");
}

QByteArray JoystickSettings::toJson() const
{
    const JoystickIdentity id = identity.sanitized();
    const QJsonObject idObj{{QStringLiteral("name"), id.name},
                            {QStringLiteral("vendor"), int(id.vendor)},
                            {QStringLiteral("product"), int(id.product)},
                            {QStringLiteral("version"), int(id.version)},
                            {QStringLiteral("buttons"), id.buttons}};
    const QJsonObject root{{QStringLiteral("version"), FormatVersion},
                           {QStringLiteral("allowed"), allowed},
                           {QStringLiteral("identity"), idObj}};
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

namespace {
/// An integer field in 0..max, or the default when it is missing, not a number, fractional, or out of range.
int intField(const QJsonObject &o, const char *key, int max, int fallback)
{
    const QJsonValue v = o.value(QLatin1String(key));
    if (!v.isDouble()) return fallback;
    const double d = v.toDouble();
    if (d < 0 || d > max || d != double(int(d))) return fallback;
    return int(d);
}
} // namespace

bool JoystickSettings::fromJson(const QByteArray &json, JoystickSettings *out, QString *error)
{
    *out = {};
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (doc.isNull() || !doc.isObject()) {
        if (error) *error = QStringLiteral("invalid JSON: %1").arg(pe.errorString());
        return false;
    }
    const QJsonObject root = doc.object();
    const int version = root.value(QStringLiteral("version")).toInt(-1);
    if (version != FormatVersion) {
        if (error) *error = QStringLiteral("unsupported joystick settings version %1").arg(version);
        return false;
    }
    JoystickSettings s;
    s.allowed = root.value(QStringLiteral("allowed")).isBool() ? root.value(QStringLiteral("allowed")).toBool() : true;
    const QJsonObject id = root.value(QStringLiteral("identity")).toObject();
    const JoystickIdentity def;
    if (id.value(QStringLiteral("name")).isString()) s.identity.name = id.value(QStringLiteral("name")).toString();
    s.identity.vendor = quint16(intField(id, "vendor", 0xffff, def.vendor));
    s.identity.product = quint16(intField(id, "product", 0xffff, def.product));
    s.identity.version = quint16(intField(id, "version", 0xffff, def.version));
    s.identity.buttons = intField(id, "buttons", JoystickIdentity::MaxButtons, def.buttons);
    s.identity = s.identity.sanitized();
    *out = s;
    return true;
}

bool JoystickSettings::load(const QString &path, JoystickSettings *out, QString *error)
{
    *out = {};
    QFile f(path);
    if (!f.exists()) return true;
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("cannot read %1: %2").arg(path, f.errorString());
        return false;
    }
    return fromJson(f.readAll(), out, error);
}

bool JoystickSettings::save(const QString &path, const JoystickSettings &settings, QString *error)
{
    const QString dir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir)) {
        if (error) *error = QStringLiteral("cannot create %1").arg(dir);
        return false;
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(settings.toJson()) < 0 || !f.commit()) {
        if (error) *error = QStringLiteral("cannot write %1: %2").arg(path, f.errorString());
        return false;
    }
    return true;
}
