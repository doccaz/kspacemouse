// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <map>
#include <optional>

/// Keys are stored as physical keys (Linux evdev codes) with short names, not as the characters they produce: what a
/// layout does with them is the compositor's business. The names are the ones in the table, lower case.
namespace KeyNames {
int codeFor(const QString &name);   ///< 0 if unknown; case and surrounding spaces do not matter
QString nameFor(int code);          ///< empty if the code is not in the table
QString displayFor(int code);       ///< "Ctrl", "Z", "Page Up"...
QStringList allNames();
} // namespace KeyNames

/// One thing a device button can do on the desktop: press a key combination, or click a mouse button. A "tap" presses
/// and releases when the button goes down; a "hold" keeps the keys down until the button comes up.
struct Action {
    enum Type { Keys, Click };
    static int maxKeys() { return 6; }

    Type type = Keys;
    QList<int> keys;       ///< evdev key codes, pressed in this order and released in reverse
    int mouseButton = 0;   ///< BTN_LEFT / BTN_RIGHT / BTN_MIDDLE for a click
    bool hold = false;

    bool isValid() const;
    QJsonObject toJson() const;
    /// nullopt for anything that is not a valid action.
    static std::optional<Action> fromJson(const QJsonObject &json);
    /// A combination typed as text: "ctrl+shift+z". nullopt for anything that is not valid; keyTextProblem says why.
    static std::optional<Action> fromKeyText(const QString &text, bool hold);
    static QString keyTextProblem(const QString &text); ///< empty when the text is a valid combination
    QString keyText() const;                            ///< "ctrl+shift+z"; empty for a click
    /// "Ctrl+Shift+Z", "Hold Space", "Middle click"
    QString summary() const;
    bool operator==(const Action &o) const { return type == o.type && keys == o.keys && mouseButton == o.mouseButton && hold == o.hold; }
};

/// The action of each device button (a global default; profiles may override later).
class ActionBindings
{
public:
    static int maxButtons() { return 64; }

    bool set(int button, const Action &action); ///< false if invalid or unchanged
    bool clear(int button);
    std::optional<Action> get(int button) const;
    bool isEmpty() const { return m_map.empty(); }
    bool operator==(const ActionBindings &o) const { return m_map == o.m_map; }
    QJsonObject toJson() const;
    static ActionBindings fromJson(const QJsonObject &json); ///< keeps what is valid

private:
    std::map<int, Action> m_map;
};

/// What a profile says about one button: an action of its own, or explicitly nothing (switching a global action off while
/// that application has focus).
struct ButtonOverride {
    bool nothing = false;
    Action action; ///< used when \a nothing is false
    bool operator==(const ButtonOverride &o) const { return nothing == o.nothing && (nothing || action == o.action); }
};

/// The buttons a profile has something to say about. A button it does not mention keeps its global action.
class ButtonOverrides
{
public:
    bool setAction(int button, const Action &action); ///< false if invalid or unchanged
    bool setNothing(int button);
    bool clear(int button);
    std::optional<ButtonOverride> get(int button) const;
    bool isEmpty() const { return m_map.empty(); }
    bool operator==(const ButtonOverrides &o) const { return m_map == o.m_map; }
    /// {"0": {"type": "none"}, "1": {"type": "keys", ...}}
    QJsonObject toJson() const;
    static ButtonOverrides fromJson(const QJsonObject &json); ///< keeps what is valid

private:
    std::map<int, ButtonOverride> m_map;
};
