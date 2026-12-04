// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "action.h"

#include <QJsonArray>
#include <QObject>
#include <QSet>
#include <linux/input-event-codes.h>

namespace {
struct Key {
    const char *name;
    const char *display;
    int code;
};

const Key kKeys[] = {
    {"ctrl", "Ctrl", KEY_LEFTCTRL}, {"shift", "Shift", KEY_LEFTSHIFT}, {"alt", "Alt", KEY_LEFTALT}, {"meta", "Meta", KEY_LEFTMETA},
    {"a", "A", KEY_A}, {"b", "B", KEY_B}, {"c", "C", KEY_C}, {"d", "D", KEY_D}, {"e", "E", KEY_E}, {"f", "F", KEY_F}, {"g", "G", KEY_G},
    {"h", "H", KEY_H}, {"i", "I", KEY_I}, {"j", "J", KEY_J}, {"k", "K", KEY_K}, {"l", "L", KEY_L}, {"m", "M", KEY_M}, {"n", "N", KEY_N},
    {"o", "O", KEY_O}, {"p", "P", KEY_P}, {"q", "Q", KEY_Q}, {"r", "R", KEY_R}, {"s", "S", KEY_S}, {"t", "T", KEY_T}, {"u", "U", KEY_U},
    {"v", "V", KEY_V}, {"w", "W", KEY_W}, {"x", "X", KEY_X}, {"y", "Y", KEY_Y}, {"z", "Z", KEY_Z},
    {"1", "1", KEY_1}, {"2", "2", KEY_2}, {"3", "3", KEY_3}, {"4", "4", KEY_4}, {"5", "5", KEY_5},
    {"6", "6", KEY_6}, {"7", "7", KEY_7}, {"8", "8", KEY_8}, {"9", "9", KEY_9}, {"0", "0", KEY_0},
    {"f1", "F1", KEY_F1}, {"f2", "F2", KEY_F2}, {"f3", "F3", KEY_F3}, {"f4", "F4", KEY_F4}, {"f5", "F5", KEY_F5}, {"f6", "F6", KEY_F6},
    {"f7", "F7", KEY_F7}, {"f8", "F8", KEY_F8}, {"f9", "F9", KEY_F9}, {"f10", "F10", KEY_F10}, {"f11", "F11", KEY_F11}, {"f12", "F12", KEY_F12},
    {"f13", "F13", KEY_F13}, {"f14", "F14", KEY_F14}, {"f15", "F15", KEY_F15}, {"f16", "F16", KEY_F16}, {"f17", "F17", KEY_F17},
    {"f18", "F18", KEY_F18}, {"f19", "F19", KEY_F19}, {"f20", "F20", KEY_F20}, {"f21", "F21", KEY_F21}, {"f22", "F22", KEY_F22},
    {"f23", "F23", KEY_F23}, {"f24", "F24", KEY_F24},
    {"enter", "Enter", KEY_ENTER}, {"esc", "Esc", KEY_ESC}, {"tab", "Tab", KEY_TAB}, {"space", "Space", KEY_SPACE},
    {"backspace", "Backspace", KEY_BACKSPACE}, {"delete", "Delete", KEY_DELETE}, {"insert", "Insert", KEY_INSERT},
    {"home", "Home", KEY_HOME}, {"end", "End", KEY_END}, {"pageup", "Page Up", KEY_PAGEUP}, {"pagedown", "Page Down", KEY_PAGEDOWN},
    {"up", "Up", KEY_UP}, {"down", "Down", KEY_DOWN}, {"left", "Left", KEY_LEFT}, {"right", "Right", KEY_RIGHT},
    {"minus", "-", KEY_MINUS}, {"equal", "=", KEY_EQUAL}, {"comma", ",", KEY_COMMA}, {"dot", ".", KEY_DOT}, {"slash", "/", KEY_SLASH},
    {"semicolon", ";", KEY_SEMICOLON}, {"apostrophe", "'", KEY_APOSTROPHE}, {"grave", "`", KEY_GRAVE},
    {"leftbrace", "[", KEY_LEFTBRACE}, {"rightbrace", "]", KEY_RIGHTBRACE}, {"backslash", "\\", KEY_BACKSLASH},
};

struct Mouse {
    const char *name;
    const char *display;
    int code;
};
const Mouse kMouse[] = {{"left", "Left", BTN_LEFT}, {"right", "Right", BTN_RIGHT}, {"middle", "Middle", BTN_MIDDLE}};

const Key *findKey(const QString &name)
{
    const QString n = name.trimmed().toLower();
    if (n.isEmpty()) return nullptr;
    for (const Key &k : kKeys)
        if (n == QLatin1String(k.name)) return &k;
    return nullptr;
}
const Key *findKey(int code)
{
    for (const Key &k : kKeys)
        if (k.code == code) return &k;
    return nullptr;
}
const Mouse *findMouse(const QString &name)
{
    const QString n = name.trimmed().toLower();
    for (const Mouse &m : kMouse)
        if (n == QLatin1String(m.name)) return &m;
    return nullptr;
}
const Mouse *findMouse(int code)
{
    for (const Mouse &m : kMouse)
        if (m.code == code) return &m;
    return nullptr;
}
} // namespace

int KeyNames::codeFor(const QString &name)
{
    const Key *k = findKey(name);
    return k ? k->code : 0;
}
QString KeyNames::nameFor(int code)
{
    const Key *k = findKey(code);
    return k ? QString::fromLatin1(k->name) : QString();
}
QString KeyNames::displayFor(int code)
{
    const Key *k = findKey(code);
    return k ? QString::fromLatin1(k->display) : QString();
}
QStringList KeyNames::allNames()
{
    QStringList out;
    for (const Key &k : kKeys) out << QString::fromLatin1(k.name);
    return out;
}

bool Action::isValid() const
{
    if (type == Click) return findMouse(mouseButton) != nullptr;
    if (keys.isEmpty() || keys.size() > maxKeys()) return false;
    QSet<int> seen;
    for (int k : keys) {
        if (!findKey(k) || seen.contains(k)) return false;
        seen.insert(k);
    }
    return true;
}

QJsonObject Action::toJson() const
{
    QJsonObject o;
    if (type == Click) {
        o.insert(QStringLiteral("type"), QStringLiteral("click"));
        const Mouse *m = findMouse(mouseButton);
        o.insert(QStringLiteral("button"), m ? QString::fromLatin1(m->name) : QString());
    } else {
        o.insert(QStringLiteral("type"), QStringLiteral("keys"));
        QJsonArray names;
        for (int k : keys) names.append(KeyNames::nameFor(k));
        o.insert(QStringLiteral("keys"), names);
    }
    if (hold) o.insert(QStringLiteral("hold"), true);
    return o;
}

std::optional<Action> Action::fromJson(const QJsonObject &json)
{
    if (!json.value(QStringLiteral("type")).isString()) return std::nullopt;
    Action a;
    if (json.contains(QStringLiteral("hold"))) {
        if (!json.value(QStringLiteral("hold")).isBool()) return std::nullopt;
        a.hold = json.value(QStringLiteral("hold")).toBool();
    }
    const QString type = json.value(QStringLiteral("type")).toString();
    if (type == QLatin1String("keys")) {
        a.type = Keys;
        if (!json.value(QStringLiteral("keys")).isArray()) return std::nullopt;
        for (const QJsonValue &v : json.value(QStringLiteral("keys")).toArray()) {
            if (!v.isString()) return std::nullopt;
            const int code = KeyNames::codeFor(v.toString());
            if (code == 0) return std::nullopt;
            a.keys.append(code);
        }
    } else if (type == QLatin1String("click")) {
        a.type = Click;
        if (!json.value(QStringLiteral("button")).isString()) return std::nullopt;
        const Mouse *m = findMouse(json.value(QStringLiteral("button")).toString());
        if (!m) return std::nullopt;
        a.mouseButton = m->code;
    } else {
        return std::nullopt;
    }
    if (!a.isValid()) return std::nullopt;
    return a;
}

QString Action::keyTextProblem(const QString &text)
{
    if (text.trimmed().isEmpty()) return QObject::tr("Type a key combination, for example ctrl+z");
    QSet<int> seen;
    const QStringList parts = text.split(QLatin1Char('+'));
    for (const QString &raw : parts) {
        const QString name = raw.trimmed();
        if (name.isEmpty()) return QObject::tr("Keys are joined with +, for example ctrl+shift+z");
        const int code = KeyNames::codeFor(name);
        if (code == 0) return QObject::tr("Unknown key: %1").arg(name);
        if (seen.contains(code)) return QObject::tr("The key %1 is there twice").arg(name);
        seen.insert(code);
    }
    if (parts.size() > maxKeys()) return QObject::tr("At most %1 keys at once").arg(maxKeys());
    return QString();
}

std::optional<Action> Action::fromKeyText(const QString &text, bool hold)
{
    if (!keyTextProblem(text).isEmpty()) return std::nullopt;
    Action a;
    a.type = Keys;
    a.hold = hold;
    for (const QString &name : text.split(QLatin1Char('+'))) a.keys.append(KeyNames::codeFor(name));
    return a.isValid() ? std::optional<Action>(a) : std::nullopt;
}

QString Action::keyText() const
{
    if (type != Keys) return QString();
    QStringList names;
    for (int k : keys) names << KeyNames::nameFor(k);
    return names.join(QLatin1Char('+'));
}

QString Action::summary() const
{
    QString text;
    if (type == Click) {
        const Mouse *m = findMouse(mouseButton);
        text = (m ? QString::fromLatin1(m->display) : QStringLiteral("?")) + QStringLiteral(" click");
    } else {
        QStringList parts;
        for (int k : keys) parts << KeyNames::displayFor(k);
        text = parts.join(QLatin1Char('+'));
    }
    return hold ? QStringLiteral("Hold ") + text : text;
}

bool ActionBindings::set(int button, const Action &action)
{
    if (button < 0 || button >= maxButtons() || !action.isValid()) return false;
    const auto it = m_map.find(button);
    if (it != m_map.end() && it->second == action) return false;
    m_map[button] = action;
    return true;
}

bool ActionBindings::clear(int button)
{
    return m_map.erase(button) > 0;
}

std::optional<Action> ActionBindings::get(int button) const
{
    const auto it = m_map.find(button);
    if (it == m_map.end()) return std::nullopt;
    return it->second;
}

QJsonObject ActionBindings::toJson() const
{
    QJsonObject o;
    for (const auto &b : m_map) o.insert(QString::number(b.first), b.second.toJson());
    return o;
}

ActionBindings ActionBindings::fromJson(const QJsonObject &json)
{
    ActionBindings out;
    for (auto it = json.begin(); it != json.end(); ++it) {
        bool isNumber = false;
        const int button = it.key().toInt(&isNumber);
        if (!isNumber || !it.value().isObject()) continue;
        if (const auto a = Action::fromJson(it.value().toObject())) out.set(button, *a);
    }
    return out;
}

bool ButtonOverrides::setAction(int button, const Action &action)
{
    if (button < 0 || button >= ActionBindings::maxButtons() || !action.isValid()) return false;
    ButtonOverride o;
    o.action = action;
    const auto it = m_map.find(button);
    if (it != m_map.end() && it->second == o) return false;
    m_map[button] = o;
    return true;
}

bool ButtonOverrides::setNothing(int button)
{
    if (button < 0 || button >= ActionBindings::maxButtons()) return false;
    ButtonOverride o;
    o.nothing = true;
    const auto it = m_map.find(button);
    if (it != m_map.end() && it->second == o) return false;
    m_map[button] = o;
    return true;
}

bool ButtonOverrides::clear(int button)
{
    return m_map.erase(button) > 0;
}

std::optional<ButtonOverride> ButtonOverrides::get(int button) const
{
    const auto it = m_map.find(button);
    if (it == m_map.end()) return std::nullopt;
    return it->second;
}

QJsonObject ButtonOverrides::toJson() const
{
    QJsonObject out;
    for (const auto &b : m_map)
        out.insert(QString::number(b.first), b.second.nothing ? QJsonObject{{QStringLiteral("type"), QStringLiteral("none")}} : b.second.action.toJson());
    return out;
}

ButtonOverrides ButtonOverrides::fromJson(const QJsonObject &json)
{
    ButtonOverrides out;
    for (auto it = json.begin(); it != json.end(); ++it) {
        bool isNumber = false;
        const int button = it.key().toInt(&isNumber);
        if (!isNumber || !it.value().isObject()) continue;
        const QJsonObject o = it.value().toObject();
        if (o.value(QStringLiteral("type")).toString() == QLatin1String("none")) out.setNothing(button);
        else if (const auto a = Action::fromJson(o)) out.setAction(button, *a);
    }
    return out;
}
