// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "action.h"
#include "daemoncore.h"
#include "inputsender.h"
#include "radialmenu.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QSet>
#include <functional>

/// Turns raw button presses into desktop input. One router decides who acts on a press:
///  - a page the web bridge is driving owns the buttons (see setBridgeOwnsButtons);
///  - a button spacenavd binds itself (a built-in action or a key) is left to spacenavd, which already consumes it;
///  - otherwise the action configured for the button runs, if any.
/// Whatever is held is released when the button comes up, the daemon pauses, the device goes away, the configuration
/// changes, or the engine is destroyed, so no modifier is ever left stuck. A key used by several held buttons stays
/// down until the last of them lets go.
class ActionEngine : public QObject
{
    Q_OBJECT
public:
    ActionEngine(DaemonCore *core, InputSender *sender, QObject *parent = nullptr);
    ~ActionEngine() override;

    static QString defaultSettingsPath();
    void setSettingsPath(const QString &path) { m_settingsPath = path; }
    /// Reads the saved actions (nothing is created on disk by loading).
    void load();
    /// True while a page the bridge is driving should get the buttons instead.
    void setBridgeOwnsButtons(std::function<bool()> owns) { m_bridgeOwns = std::move(owns); }

    /// True for a button that is a joystick button right now (the joystick mode owns it, so it has no action).
    void setJoystickOwnsButton(std::function<bool(int)> owns) { m_joystickOwns = std::move(owns); }

    /// What the active profile says about the buttons (null when no profile is active). An entry of its own beats the global
    /// action; "nothing" switches the global one off for that application; no entry keeps the global action.
    void setProfileButtons(std::function<const ButtonOverrides *()> provider) { m_profileButtons = std::move(provider); }
    /// Call when the active profile changes: whatever is held was meant for the old application and is released.
    void profileChanged()
    {
        closeRadial();
        releaseAll();
    }
    /// The menu a Radial action opens. Without one such buttons do nothing.
    void setRadialMenu(RadialMenu *menu);

    /// How programs are started (a Run action). The default starts them detached, with no shell; tests replace it.
    using Launcher = std::function<bool(const QString &program, const QStringList &args)>;
    void setLauncher(Launcher launcher) { m_launcher = std::move(launcher); }
    /// How often a held scroll action repeats, in milliseconds.
    void setScrollRepeatInterval(int ms) { m_scrollTimer.setInterval(ms); }

    const ActionBindings &bindings() const { return m_bindings; }
    bool setAction(int button, const Action &action); ///< saved at once; false if invalid or unchanged
    bool clearAction(int button);

    /// Do we know which buttons spacenavd binds itself? Nothing is sent before that, so no press fires twice.
    bool ready() const { return m_boundKnown; }
    /// Why input cannot be sent (empty when it can, or when nothing has been tried yet).
    QString error() const { return m_error; }

    void releaseAll();

Q_SIGNALS:
    void changed();

private:
    void onRawButton(int button, bool pressed);
    void reloadSpacenavdBindings();
    void perform(const Action &action, int button);
    void openRadial(const Action &action, int button);
    void closeRadial();
    void tap(const Action &action);
    void scrollOnce(const Action &action);
    void startMacro(const Action &action);
    void continueMacro();
    void abortMacro();
    void down(int code);
    void up(int code);
    void save() const;

    DaemonCore *m_core;
    InputSender *m_sender;
    std::function<bool(int)> m_joystickOwns;
    ActionBindings m_bindings;
    std::function<bool()> m_bridgeOwns;
    std::function<const ButtonOverrides *()> m_profileButtons;
    QPointer<RadialMenu> m_radial;
    std::optional<Action> m_radialAction; ///< the menu on screen, as it was when it opened
    int m_radialButton = -1;
    QSet<int> m_spacenavdBound;
    QHash<int, Action> m_held;   ///< button -> the hold action it is keeping down
    QHash<int, int> m_downCount; ///< key code -> how many held actions need it down
    QHash<int, Action> m_scrolling; ///< button -> the scroll it repeats while held
    QTimer m_scrollTimer;
    Launcher m_launcher;
    struct MacroRun {
        Action action;
        int next = 0;
    };
    std::optional<MacroRun> m_macro;
    QTimer m_macroTimer;
    QString m_settingsPath, m_error;
    bool m_boundKnown = false;
    int m_generation = 0;
};
