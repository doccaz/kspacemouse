// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "actionengine.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

QString ActionEngine::defaultSettingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/kspacemouse/actions.json");
}

ActionEngine::ActionEngine(DaemonCore *core, InputSender *sender, QObject *parent)
    : QObject(parent), m_core(core), m_sender(sender), m_settingsPath(defaultSettingsPath())
{
    connect(core, &DaemonCore::rawButton, this, &ActionEngine::onRawButton);
    connect(core, &DaemonCore::pausedChanged, this, [this](bool paused) { if (paused) releaseAll(); });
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
        if (!m_core->hasDevice()) releaseAll();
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
        const auto it = m_held.find(button);
        if (it == m_held.end()) return;
        const Action a = it.value();
        m_held.erase(it);
        if (a.type == Action::Click) up(a.mouseButton);
        else for (int i = a.keys.size() - 1; i >= 0; --i) up(a.keys.at(i));
        return;
    }
    if (m_held.contains(button)) return; // a duplicate down event
    if (!m_boundKnown) return;
    if (m_bridgeOwns && m_bridgeOwns()) return;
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
    if (!m_sender->available()) {
        if (m_error != m_sender->error()) { m_error = m_sender->error(); Q_EMIT changed(); }
        return;
    }
    if (!m_error.isEmpty()) { m_error.clear(); Q_EMIT changed(); }

    if (action->type == Action::Click) down(action->mouseButton);
    else for (int k : action->keys) down(k);
    if (action->hold) {
        m_held.insert(button, *action);
    } else {
        if (action->type == Action::Click) up(action->mouseButton);
        else for (int i = action->keys.size() - 1; i >= 0; --i) up(action->keys.at(i));
    }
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
