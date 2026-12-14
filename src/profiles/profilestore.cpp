// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "profilestore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <algorithm>

namespace ProfileStore {

static QJsonArray strings(const QStringList &l)
{
    QJsonArray a;
    for (const QString &s : l) a << s;
    return a;
}

static QJsonObject joystickToJson(const JoystickOverrides &j)
{
    QJsonObject o;
    o[QStringLiteral("enabled")] = j.enabled;
    if (j.mapping) {
        QJsonArray axes;
        for (const Joystick::AxisConfig &a : j.mapping->axes)
            axes << QJsonObject{{QStringLiteral("source"), a.source},
                                {QStringLiteral("invert"), a.invert},
                                {QStringLiteral("deadZone"), a.deadZone},
                                {QStringLiteral("curve"), a.curve}};
        o[QStringLiteral("axes")] = axes;
    }
    if (j.buttons) {
        QJsonObject b;
        QList<int> keys = j.buttons->keys();
        std::sort(keys.begin(), keys.end());
        for (int k : keys) b[QString::number(k)] = j.buttons->value(k);
        o[QStringLiteral("buttons")] = b;
    }
    return o;
}

QByteArray toJson(const ProfileSet &set)
{
    QJsonArray profiles;
    for (const Profile &p : set.profiles) {
        QJsonObject o{{QStringLiteral("id"), p.id}, {QStringLiteral("name"), p.name}};
        o[QStringLiteral("match")] = QJsonObject{{QStringLiteral("appIds"), strings(p.appIds)},
                                                 {QStringLiteral("classes"), strings(p.classes)},
                                                 {QStringLiteral("titleRegex"), p.titleRegex}};
        QJsonObject m;
        if (p.motion.sensitivity) m[QStringLiteral("sensitivity")] = *p.motion.sensitivity;
        if (p.motion.axisSensitivity) {
            QJsonArray a;
            for (double v : *p.motion.axisSensitivity) a << v;
            m[QStringLiteral("axisSensitivity")] = a;
        }
        if (p.motion.invert) {
            QJsonArray a;
            for (bool v : *p.motion.invert) a << v;
            m[QStringLiteral("invert")] = a;
        }
        if (p.motion.swapYZ) m[QStringLiteral("swapYZ")] = *p.motion.swapYZ;
        if (!m.isEmpty()) o[QStringLiteral("motion")] = m;
        if (!p.bridge.isEmpty()) {
            QJsonObject b;
            if (p.bridge.deadZone) b[QStringLiteral("deadZone")] = *p.bridge.deadZone;
            if (p.bridge.curve) b[QStringLiteral("curve")] = *p.bridge.curve;
            o[QStringLiteral("bridge")] = b;
        }
        if (!p.joystick.isEmpty()) o[QStringLiteral("joystick")] = joystickToJson(p.joystick);
        if (!p.buttons.isEmpty()) o[QStringLiteral("buttons")] = p.buttons.toJson(); // optional, so files without it stay as they were
        profiles << o;
    }
    QJsonObject root{{QStringLiteral("version"), FormatVersion}, {QStringLiteral("profiles"), profiles}};
    if (!set.defaultId.isEmpty()) root[QStringLiteral("default")] = set.defaultId;
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool validate(const ProfileSet &set, QString *error)
{
    QSet<QString> seen;
    for (const Profile &p : set.profiles) {
        if (p.id.isEmpty()) {
            if (error) *error = QStringLiteral("a profile has no id");
            return false;
        }
        if (seen.contains(p.id)) {
            if (error) *error = QStringLiteral("duplicate profile id '%1'").arg(p.id);
            return false;
        }
        seen.insert(p.id);
    }
    return true;
}

static QStringList toStrings(const QJsonValue &v)
{
    QStringList l;
    for (const QJsonValue &e : v.toArray()) l << e.toString();
    return l;
}

/// A joystick block: values of the wrong type fall back to the default, numbers are pulled into range; only an axes
/// list of the wrong length is an error (so a half-written mapping never half applies).
static bool joystickFromJson(const QJsonObject &o, const QString &id, JoystickOverrides *out, QString *error)
{
    JoystickOverrides j;
    j.enabled = o.value(QStringLiteral("enabled")).toBool(false);
    if (o.contains(QStringLiteral("axes"))) {
        const QJsonArray a = o.value(QStringLiteral("axes")).toArray();
        if (a.size() != Joystick::AxisCount) {
            if (error) *error = QStringLiteral("profile '%1': joystick axes needs %2 entries").arg(id).arg(Joystick::AxisCount);
            return false;
        }
        Joystick::Config c;
        for (int i = 0; i < Joystick::AxisCount; ++i) {
            const QJsonObject e = a[i].toObject();
            Joystick::AxisConfig &ax = c.axes[i];
            ax.source = e.value(QStringLiteral("source")).isDouble() ? e.value(QStringLiteral("source")).toInt(-1) : i;
            ax.invert = e.value(QStringLiteral("invert")).toBool(false);
            ax.deadZone = e.value(QStringLiteral("deadZone")).toDouble(0.0);
            ax.curve = e.value(QStringLiteral("curve")).toDouble(1.0);
        }
        j.mapping = Joystick::sanitize(c);
    }
    if (o.value(QStringLiteral("buttons")).isObject()) {
        const QJsonObject b = o.value(QStringLiteral("buttons")).toObject();
        QHash<int, int> map;
        for (auto it = b.begin(); it != b.end(); ++it) {
            bool ok = false;
            const int device = it.key().toInt(&ok);
            if (!ok || device < 0 || !it.value().isDouble()) continue;
            const int joy = it.value().toInt(-1);
            if (joy < 0 || joy >= 32) continue; // JoystickIdentity::MaxButtons
            map.insert(device, joy);
        }
        j.buttons = map;
    }
    *out = j;
    return true;
}

bool fromJson(const QByteArray &json, ProfileSet *out, QString *error)
{
    *out = {};
    auto fail = [&](const QString &msg) { if (error) *error = msg; *out = {}; return false; };

    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (doc.isNull() || !doc.isObject()) return fail(QStringLiteral("invalid JSON: %1").arg(pe.errorString()));
    const QJsonObject root = doc.object();
    const int version = root.value(QStringLiteral("version")).toInt(-1);
    if (version != FormatVersion) return fail(QStringLiteral("unsupported profiles version %1").arg(version));

    ProfileSet set;
    set.defaultId = root.value(QStringLiteral("default")).toString();
    for (const QJsonValue &pv : root.value(QStringLiteral("profiles")).toArray()) {
        const QJsonObject o = pv.toObject();
        Profile p;
        p.id = o.value(QStringLiteral("id")).toString();
        p.name = o.value(QStringLiteral("name")).toString();
        const QJsonObject match = o.value(QStringLiteral("match")).toObject();
        p.appIds = toStrings(match.value(QStringLiteral("appIds")));
        p.classes = toStrings(match.value(QStringLiteral("classes")));
        p.titleRegex = match.value(QStringLiteral("titleRegex")).toString();
        const QJsonObject m = o.value(QStringLiteral("motion")).toObject();
        if (m.contains(QStringLiteral("sensitivity"))) p.motion.sensitivity = m.value(QStringLiteral("sensitivity")).toDouble();
        if (m.contains(QStringLiteral("axisSensitivity"))) {
            const QJsonArray a = m.value(QStringLiteral("axisSensitivity")).toArray();
            if (a.size() != 6) return fail(QStringLiteral("profile '%1': axisSensitivity needs 6 values").arg(p.id));
            std::array<double, 6> arr;
            for (int i = 0; i < 6; ++i) arr[i] = a[i].toDouble();
            p.motion.axisSensitivity = arr;
        }
        if (m.contains(QStringLiteral("invert"))) {
            const QJsonArray a = m.value(QStringLiteral("invert")).toArray();
            if (a.size() != 6) return fail(QStringLiteral("profile '%1': invert needs 6 values").arg(p.id));
            std::array<bool, 6> arr;
            for (int i = 0; i < 6; ++i) arr[i] = a[i].toBool();
            p.motion.invert = arr;
        }
        if (m.contains(QStringLiteral("swapYZ"))) p.motion.swapYZ = m.value(QStringLiteral("swapYZ")).toBool();
        const QJsonObject br = o.value(QStringLiteral("bridge")).toObject();
        if (br.value(QStringLiteral("deadZone")).isDouble()) p.bridge.deadZone = br.value(QStringLiteral("deadZone")).toDouble();
        if (br.value(QStringLiteral("curve")).isDouble()) p.bridge.curve = br.value(QStringLiteral("curve")).toDouble();
        if (o.value(QStringLiteral("joystick")).isObject()
            && !joystickFromJson(o.value(QStringLiteral("joystick")).toObject(), p.id, &p.joystick, error))
            return fail(error && !error->isEmpty() ? *error : QStringLiteral("bad joystick block"));
        if (o.value(QStringLiteral("buttons")).isObject()) p.buttons = ButtonOverrides::fromJson(o.value(QStringLiteral("buttons")).toObject());
        set.profiles << p;
    }
    QString verr;
    if (!validate(set, &verr)) return fail(verr);
    *out = set;
    return true;
}

bool load(const QString &path, ProfileSet *out, QString *error)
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

bool save(const QString &path, const ProfileSet &set, QString *error)
{
    const QString dir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir)) {
        if (error) *error = QStringLiteral("cannot create %1").arg(dir);
        return false;
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(toJson(set)) < 0 || !f.commit()) {
        if (error) *error = QStringLiteral("cannot write %1: %2").arg(path, f.errorString());
        return false;
    }
    return true;
}

} // namespace ProfileStore
