// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <map>
#include <memory>
#include <optional>
#include <vector>

/// Keys are stored as physical keys (Linux evdev codes) with short names, not as the characters they produce: what a
/// layout does with them is the compositor's business. The names are the ones in the table, lower case.
namespace KeyNames {
int codeFor(const QString &name);   ///< 0 if unknown; case and surrounding spaces do not matter
QString nameFor(int code);          ///< empty if the code is not in the table
QString displayFor(int code);       ///< "Ctrl", "Z", "Page Up"...
QStringList allNames();
} // namespace KeyNames

/// One step of a macro.
struct MacroStep {
    enum Kind { KeyCombo, ClickStep, ScrollStep, Wait };
    Kind kind = KeyCombo;
    QList<int> keys;           ///< KeyCombo: pressed in order, released in reverse
    int mouseButton = 0;       ///< ClickStep
    int scrollDirection = 0;   ///< ScrollStep (an Action::ScrollDirection)
    int notches = 1;           ///< ScrollStep
    int ms = 0;                ///< Wait
    bool operator==(const MacroStep &o) const
    {
        return kind == o.kind && keys == o.keys && mouseButton == o.mouseButton && scrollDirection == o.scrollDirection && notches == o.notches && ms == o.ms;
    }
};

struct Action;

/// One slice of a radial menu: a label (empty: show the action's summary) and what it does (null: an empty slice).
struct RadialSlot {
    QString label;
    std::shared_ptr<const Action> action;
    bool operator==(const RadialSlot &o) const;
};

/// One thing a device button can do on the desktop: press a key combination, click or scroll, run a program, or play a
/// short macro. For keys, clicks and scrolls a "tap" happens when the button goes down, and a "hold" keeps the keys or
/// the mouse button down (or keeps scrolling) until the button comes up.
struct Action {
    enum Type { Keys, Click, Scroll, Run, Macro, Radial };
    enum ScrollDirection { ScrollUp, ScrollDown, ScrollLeft, ScrollRight };
    static int maxKeys() { return 6; }
    static int maxNotches() { return 20; }
    static int maxSteps() { return 32; }
    static int maxWaitMs() { return 5000; }
    static int maxTotalWaitMs() { return 15000; }
    static int maxSlots() { return 8; }
    static int maxLabel() { return 24; }

    Type type = Keys;
    QList<int> keys;       ///< Keys: evdev key codes, pressed in this order and released in reverse
    int mouseButton = 0;   ///< Click: BTN_LEFT / BTN_RIGHT / BTN_MIDDLE
    bool hold = false;
    int scrollDirection = ScrollUp; ///< Scroll
    int notches = 1;                ///< Scroll: wheel notches per step (a hold repeats the step)
    QString program;       ///< Run: never passed through a shell
    QStringList args;
    QList<MacroStep> steps; ///< Macro
    /// Radial: the slices, clockwise from North (one to eight). Each holds an ordinary action that runs as a tap, never
    /// another menu. The button opens the menu; the puck picks.
    std::vector<RadialSlot> slots;
    /// Radial: whether shoving the puck out to its limit picks the lit slice (off by default; otherwise a second tap picks).
    bool flick = false;

    bool isValid() const;
    /// Radial: how many slices the menu is drawn with, 4 for up to four slots and 8 beyond that.
    int radialSlotCount() const { return slots.size() <= 4 ? 4 : 8; }
    /// Radial: one label per drawn slice (the slot's own, else its action's summary, else empty).
    QStringList radialLabels() const;
    QJsonObject toJson() const;
    /// nullopt for anything that is not a valid action.
    static std::optional<Action> fromJson(const QJsonObject &json);
    /// A combination typed as text: "ctrl+shift+z". nullopt for anything that is not valid; keyTextProblem says why.
    static std::optional<Action> fromKeyText(const QString &text, bool hold);
    static QString keyTextProblem(const QString &text); ///< empty when the text is a valid combination
    QString keyText() const;                            ///< "ctrl+shift+z"; empty unless this is a key action
    /// A command typed as text: firefox --new-window "a b". Words are split on spaces, double quotes group, a backslash
    /// escapes the next character. It is run directly, with no shell.
    static std::optional<Action> fromCommandText(const QString &text);
    static QString commandTextProblem(const QString &text);
    QString commandText() const; ///< empty unless this is a Run action
    /// A macro typed as steps separated by ";": ctrl+a; wait 100; click left; scroll down 2.
    static std::optional<Action> fromMacroText(const QString &text);
    static QString macroTextProblem(const QString &text);
    QString macroText() const; ///< empty unless this is a Macro
    /// "Ctrl+Shift+Z", "Hold Space", "Middle click", "Scroll down x3", "Run firefox", "Macro: ctrl+a; wait 100"
    QString summary() const;
    bool operator==(const Action &o) const;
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
    int size() const { return int(m_map.size()); }
    bool operator==(const ButtonOverrides &o) const { return m_map == o.m_map; }
    /// {"0": {"type": "none"}, "1": {"type": "keys", ...}}
    QJsonObject toJson() const;
    static ButtonOverrides fromJson(const QJsonObject &json); ///< keeps what is valid

private:
    std::map<int, ButtonOverride> m_map;
};
