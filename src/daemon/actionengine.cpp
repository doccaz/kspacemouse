// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "actionengine.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>

QString ActionEngine::defaultSettingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/kspacemouse/actions.json");
}

ActionEngine::ActionEngine(DaemonCore *core, InputSender *sender, QObject *parent)
    : QObject(parent), m_core(core), m_sender(sender), m_settingsPath(defaultSettingsPath())
{
    m_scrollTimer.setInterval(100);
    connect(&m_scrollTimer, &QTimer::timeout, this, [this] {
        for (const Action &a : std::as_const(m_scrolling)) scrollOnce(a);
    });
    m_macroTimer.setSingleShot(true);
    connect(&m_macroTimer, &QTimer::timeout, this, &ActionEngine::continueMacro);
    m_launcher = [](const QString &program, const QStringList &args) { return QProcess::startDetached(program, args); };
    connect(core, &DaemonCore::rawButton, this, &ActionEngine::onRawButton);
    connect(core, &DaemonCore::pausedChanged, this, [this](bool paused) {
        if (paused) {
            closeRadial();
            releaseAll();
        }
    });
    connect(core, &DaemonCore::connectedChanged, this, [this](bool connected) {
        if (!connected) {
            releaseAll();
            m_boundKnown = false;
            ++m_generation;
        } else {
            reloadSpacenavdBindings();
        }
    });
    connect(core, &DaemonCore::deviceInfoChanged, this, [this] {
        if (!m_core->hasDevice()) {
            closeRadial();
            releaseAll();
        }
        reloadSpacenavdBindings();
    });
    connect(core->config(), &SpnavConfig::externallyChanged, this, [this] { reloadSpacenavdBindings(); });
    if (core->isConnected()) reloadSpacenavdBindings();
}

ActionEngine::~ActionEngine()
{
    releaseAll();
}

void ActionEngine::reloadSpacenavdBindings()
{
    const int generation = ++m_generation;
    m_core->config()->load(this, [this, generation](std::optional<SpnavConfig::Snapshot> snap) {
        if (generation != m_generation || !snap) return; // superseded, or the read failed: stay "not ready"
        QSet<int> bound;
        for (int i = 0; i < snap->buttonAction.size(); ++i)
            if (snap->buttonAction.at(i) != SpnavConfig::ActionNone) bound.insert(i);
        for (int i = 0; i < snap->keyMap.size(); ++i)
            if (snap->keyMap.at(i) != 0) bound.insert(i);
        m_spacenavdBound = bound;
        m_boundKnown = true;
        Q_EMIT changed();
    });
}

void ActionEngine::down(int code)
{
    if (++m_downCount[code] == 1) m_sender->press(code);
}

void ActionEngine::up(int code)
{
    auto it = m_downCount.find(code);
    if (it == m_downCount.end()) return;
    if (--it.value() <= 0) {
        m_downCount.erase(it);
        m_sender->release(code);
    }
}

void ActionEngine::releaseAll()
{
    m_scrolling.clear();
    m_scrollTimer.stop();
    abortMacro();
    const auto held = m_held;
    m_held.clear();
    for (auto it = held.cbegin(); it != held.cend(); ++it) {
        const Action &a = it.value();
        if (a.type == Action::Click) up(a.mouseButton);
        else for (int i = a.keys.size() - 1; i >= 0; --i) up(a.keys.at(i));
    }
    // anything still counted (should not be) goes up as well, so nothing can stay stuck
    const auto left = m_downCount;
    m_downCount.clear();
    for (auto it = left.cbegin(); it != left.cend(); ++it) m_sender->release(it.key());
}

void ActionEngine::onRawButton(int button, bool pressed)
{
    if (!pressed) { // a release always goes through, whoever owns the button now
        if (m_scrolling.remove(button) > 0 && m_scrolling.isEmpty()) m_scrollTimer.stop();
        const auto it = m_held.find(button);
        if (it == m_held.end()) return;
        const Action a = it.value();
        m_held.erase(it);
        if (a.type == Action::Click) up(a.mouseButton);
        else for (int i = a.keys.size() - 1; i >= 0; --i) up(a.keys.at(i));
        return;
    }
    if (m_radial && m_radial->isOpen()) { // a menu is up: its own button picks or cancels, any other button cancels
        if (button == m_radialButton) m_radial->toggle();
        else m_radial->cancel();
        return;
    }
    if (m_held.contains(button)) return; // a duplicate down event
    if (!m_boundKnown) return;
    if (m_bridgeOwns && m_bridgeOwns()) return;
    if (m_joystickOwns && m_joystickOwns(button)) return;
    if (m_spacenavdBound.contains(button)) return;
    std::optional<Action> action;
    const ButtonOverrides *overrides = m_profileButtons ? m_profileButtons() : nullptr;
    if (const auto o = overrides ? overrides->get(button) : std::nullopt) {
        if (o->nothing) return; // this application switches the button off
        action = o->action;
    } else {
        action = m_bindings.get(button);
    }
    if (!action) return;
    if (action->type == Action::Radial) { // drawing a menu needs no input device; what a slice does is checked when it is picked
        openRadial(*action, button);
        return;
    }
    perform(*action, button);
}

void ActionEngine::setRadialMenu(RadialMenu *menu)
{
    if (m_radial) disconnect(m_radial, nullptr, this, nullptr);
    m_radial = menu;
    if (!menu) return;
    connect(menu, &RadialMenu::picked, this, [this](int slice) {
        if (!m_radialAction || slice < 0 || slice >= int(m_radialAction->slots.size())) return;
        const RadialSlot &s = m_radialAction->slots[size_t(slice)];
        if (!s.action) return; // an empty slice
        Action a = *s.action;
        a.hold = false; // a slice is always a tap
        perform(a, -1);
    });
}

void ActionEngine::openRadial(const Action &action, int button)
{
    if (!m_radial) return;
    m_radialAction = action;
    m_radialButton = button;
    m_radial->setLayout(action.radialSlotCount(), action.radialLabels());
    m_radial->setFlick(action.flick);
    m_radial->open();
}

void ActionEngine::closeRadial()
{
    if (m_radial && m_radial->isOpen()) m_radial->cancel();
}

void ActionEngine::perform(const Action &actionRef, int button)
{
    const std::optional<Action> action = actionRef;
    if (action->type == Action::Run) { // needs no input device
        if (m_launcher(action->program, action->args)) {
            if (!m_error.isEmpty()) { m_error.clear(); Q_EMIT changed(); }
        } else {
            m_error = tr("Could not run %1").arg(action->program);
            Q_EMIT changed();
        }
        return;
    }
    if (!m_sender->available()) {
        if (m_error != m_sender->error()) { m_error = m_sender->error(); Q_EMIT changed(); }
        return;
    }
    if (!m_error.isEmpty()) { m_error.clear(); Q_EMIT changed(); }

    switch (action->type) {
    case Action::Macro:
        startMacro(*action);
        return;
    case Action::Scroll:
        scrollOnce(*action);
        if (action->hold) {
            m_scrolling.insert(button, *action);
            m_scrollTimer.start();
        }
        return;
    case Action::Click: down(action->mouseButton); break;
    case Action::Keys: for (int k : action->keys) down(k); break;
    case Action::Run:
    case Action::Radial: return;
    }
    if (action->hold) {
        m_held.insert(button, *action);
    } else {
        if (action->type == Action::Click) up(action->mouseButton);
        else for (int i = action->keys.size() - 1; i >= 0; --i) up(action->keys.at(i));
    }
}

void ActionEngine::scrollOnce(const Action &a)
{
    int h = 0, v = 0;
    switch (a.scrollDirection) {
    case Action::ScrollUp: v = a.notches; break;
    case Action::ScrollDown: v = -a.notches; break;
    case Action::ScrollLeft: h = -a.notches; break;
    case Action::ScrollRight: h = a.notches; break;
    }
    m_sender->scroll(h, v);
}

void ActionEngine::startMacro(const Action &action)
{
    if (m_macro) return; // one at a time: a press while it plays is ignored
    m_macro = MacroRun{action, 0};
    continueMacro();
}

void ActionEngine::continueMacro()
{
    // Runs steps until a wait, which hands over to the timer.
    while (m_macro && m_macro->next < m_macro->action.steps.size()) {
        const MacroStep step = m_macro->action.steps.at(m_macro->next++);
        switch (step.kind) {
        case MacroStep::KeyCombo:
            for (int k : step.keys) down(k);
            for (int i = step.keys.size() - 1; i >= 0; --i) up(step.keys.at(i));
            break;
        case MacroStep::ClickStep:
            down(step.mouseButton);
            up(step.mouseButton);
            break;
        case MacroStep::ScrollStep: {
            Action s;
            s.type = Action::Scroll;
            s.scrollDirection = step.scrollDirection;
            s.notches = step.notches;
            scrollOnce(s);
            break;
        }
        case MacroStep::Wait:
            m_macroTimer.start(step.ms);
            return;
        }
    }
    m_macro.reset();
}

void ActionEngine::abortMacro()
{
    m_macroTimer.stop();
    m_macro.reset();
}

bool ActionEngine::setAction(int button, const Action &action)
{
    releaseAll(); // whatever was held belongs to the old configuration
    if (!m_bindings.set(button, action)) return false;
    save();
    Q_EMIT changed();
    return true;
}

bool ActionEngine::clearAction(int button)
{
    releaseAll();
    if (!m_bindings.clear(button)) return false;
    save();
    Q_EMIT changed();
    return true;
}

void ActionEngine::load()
{
    m_bindings = ActionBindings();
    QFile f(m_settingsPath);
    if (f.exists() && f.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        if (doc.isObject()) m_bindings = ActionBindings::fromJson(doc.object().value(QStringLiteral("buttons")).toObject());
        else qWarning("actions: %s is not usable, no actions loaded", qPrintable(m_settingsPath));
    }
    Q_EMIT changed();
}

void ActionEngine::save() const
{
    QDir().mkpath(QFileInfo(m_settingsPath).absolutePath());
    QSaveFile f(m_settingsPath);
    if (!f.open(QIODevice::WriteOnly)) {
        qWarning("actions: cannot save %s: %s", qPrintable(m_settingsPath), qPrintable(f.errorString()));
        return;
    }
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("buttons"), m_bindings.toJson()}}).toJson(QJsonDocument::Indented));
    if (!f.commit()) qWarning("actions: cannot save %s: %s", qPrintable(m_settingsPath), qPrintable(f.errorString()));
}
