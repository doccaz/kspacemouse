// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "daemonlink.h"

#include "action.h"
#include "radialspec.h"

#include <QDBusConnection>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QProcess>
#include <QTimer>

static const QString Path = QStringLiteral("/KSpaceMouse");
static const QString Iface = QStringLiteral("org.kde.kspacemouse.Daemon");

DaemonLink::DaemonLink(QObject *parent) : QObject(parent) {}

void DaemonLink::start()
{
    if (m_started) return;
    m_started = true;
    QDBusConnection bus = QDBusConnection::sessionBus();
    m_watcher.setConnection(bus);
    m_watcher.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    m_watcher.addWatchedService(m_service);
    connect(&m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &owner) {
        if (owner.isEmpty()) setRunning(false);
        else refresh();
    });
    bus.connect(m_service, Path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"),
                this, SLOT(onPropertiesChanged(QString, QVariantMap, QStringList)));
    refresh();
}

void DaemonLink::startDaemon()
{
    // Quit from the tray leaves the unit stopped (it restarts only on failure), so the panel
    // needs its own way back. The unit is the normal route; a bare binary covers installs without it.
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, p, [p](int code, QProcess::ExitStatus st) {
        if (st != QProcess::NormalExit || code != 0) QProcess::startDetached(QStringLiteral("kspacemouse-daemon"), {});
        p->deleteLater();
    });
    connect(p, &QProcess::errorOccurred, p, [p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) { QProcess::startDetached(QStringLiteral("kspacemouse-daemon"), {}); p->deleteLater(); }
    });
    p->start(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("start"), QStringLiteral("kspacemouse-daemon.service")});
}

void DaemonLink::setRunning(bool r)
{
    if (m_running == r) return;
    m_running = r;
    if (!r) {
        if (m_picking) { m_picking = false; Q_EMIT pickingChanged(); }
        if (!m_window.isEmpty()) { m_window.clear(); Q_EMIT activeWindowChanged(); }
        if (!m_profile.isEmpty()) { m_profile.clear(); Q_EMIT activeProfileChanged(); }
        if (!m_bridge.isEmpty()) { m_bridge.clear(); }
    }
    Q_EMIT runningChanged();
    Q_EMIT bridgeChanged();
    Q_EMIT joystickChanged();
}

void DaemonLink::refresh()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.interface() || !bus.interface()->isServiceRegistered(m_service)) { setRunning(false); return; }
    QDBusMessage get = QDBusMessage::createMethodCall(m_service, Path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
    get << Iface;
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(get), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *self) {
        self->deleteLater();
        QDBusPendingReply<QVariantMap> r = *self;
        if (r.isError()) { setRunning(false); return; }
        setRunning(true);
        const QVariantMap props = r.value();
        const QString profile = props.value(QStringLiteral("ActiveProfile")).toString();
        if (profile != m_profile) { m_profile = profile; Q_EMIT activeProfileChanged(); }
        applyWindow(props.value(QStringLiteral("ActiveWindow")).toStringList());
        m_bridge.clear();
        applyBridge(props);
    });
}

bool DaemonLink::isOwn(const QStringList &w) const
{
    // A window without an app id is known by its class.
    const QString id = !w.value(0).isEmpty() ? w.value(0) : w.value(1);
    for (const QString &own : m_ownIds)
        if (own.compare(id, Qt::CaseInsensitive) == 0 || own.compare(w.value(1), Qt::CaseInsensitive) == 0) return true;
    return false;
}

void DaemonLink::applyWindow(const QStringList &w)
{
    if (w == m_window) return;
    m_window = w;
    Q_EMIT activeWindowChanged();
    if (m_picking && !w.isEmpty() && !isOwn(w) && !(w.value(0).isEmpty() && w.value(1).isEmpty())) {
        m_picking = false;
        Q_EMIT pickingChanged();
        Q_EMIT windowPicked(w.value(0), w.value(1), w.value(2));
    }
}

void DaemonLink::onPropertiesChanged(const QString &iface, const QVariantMap &changed, const QStringList &)
{
    if (iface != Iface) return;
    if (changed.contains(QStringLiteral("ActiveProfile"))) {
        m_profile = changed.value(QStringLiteral("ActiveProfile")).toString();
        Q_EMIT activeProfileChanged();
    }
    if (changed.contains(QStringLiteral("ActiveWindow"))) applyWindow(changed.value(QStringLiteral("ActiveWindow")).toStringList());
    applyBridge(changed);
}

void DaemonLink::applyBridge(const QVariantMap &props)
{
    bool any = false, joystick = false;
    for (auto it = props.cbegin(); it != props.cend(); ++it) {
        // the bridge, the button actions and the joystick live in the daemon too, and share this mirror
        const bool isJoystick = it.key().startsWith(QLatin1String("Joystick"));
        if (!it.key().startsWith(QLatin1String("Bridge")) && !it.key().startsWith(QLatin1String("Actions")) && it.key() != QLatin1String("ButtonActions") && !isJoystick) continue;
        m_bridge.insert(it.key(), it.value());
        (isJoystick ? joystick : any) = true;
    }
    if (any) Q_EMIT bridgeChanged();
    if (joystick) Q_EMIT joystickChanged();
}

void DaemonLink::setDaemonProperty(const QString &name, const QVariant &value)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!m_running || !bus.interface() || !bus.interface()->isServiceRegistered(m_service)) return;
    QDBusMessage set = QDBusMessage::createMethodCall(m_service, Path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Set"));
    set << Iface << name << QVariant::fromValue(QDBusVariant(value));
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(set), this);
    connect(w, &QDBusPendingCallWatcher::finished, w, &QObject::deleteLater);
}

static QVariantMap jsonProperty(const QVariantMap &bridge, const char *name)
{
    return QJsonDocument::fromJson(bridge.value(QLatin1String(name)).toString().toUtf8()).object().toVariantMap();
}
QVariantMap DaemonLink::buttonActions() const
{
    // The daemon sends each action as JSON; add what the page shows and edits as text.
    const QJsonObject all = QJsonDocument::fromJson(m_bridge.value(QStringLiteral("ButtonActions")).toString().toUtf8()).object();
    QVariantMap out;
    for (auto it = all.begin(); it != all.end(); ++it) {
        QVariantMap m = it.value().toObject().toVariantMap();
        if (const auto a = Action::fromJson(it.value().toObject())) {
            m.insert(QStringLiteral("summary"), a->summary());
            if (a->type == Action::Radial) m.insert(QStringLiteral("radial"), RadialSpec::describe(*a));
            m.insert(QStringLiteral("text"), a->type == Action::Run ? a->commandText() : (a->type == Action::Macro ? a->macroText() : a->keyText()));
        }
        out.insert(it.key(), m);
    }
    return out;
}

QString DaemonLink::keyTextProblem(const QString &keyText) const { return Action::keyTextProblem(keyText); }

QString DaemonLink::setKeysAction(int button, const QString &keyText, bool hold)
{
    const auto action = Action::fromKeyText(keyText, hold);
    if (!action) return Action::keyTextProblem(keyText);
    callDaemon(QStringLiteral("SetButtonAction"), {button, QString::fromUtf8(QJsonDocument(action->toJson()).toJson(QJsonDocument::Compact))});
    return QString();
}

QString DaemonLink::setClickAction(int button, const QString &mouseButton, bool hold)
{
    QJsonObject o{{QStringLiteral("type"), QStringLiteral("click")}, {QStringLiteral("button"), mouseButton}};
    if (hold) o.insert(QStringLiteral("hold"), true);
    const auto action = Action::fromJson(o);
    if (!action) return tr("Unknown mouse button: %1").arg(mouseButton);
    callDaemon(QStringLiteral("SetButtonAction"), {button, QString::fromUtf8(QJsonDocument(action->toJson()).toJson(QJsonDocument::Compact))});
    return QString();
}

QString DaemonLink::setScrollAction(int button, const QString &direction, int notches, bool hold)
{
    QJsonObject o{{QStringLiteral("type"), QStringLiteral("scroll")}, {QStringLiteral("direction"), direction}, {QStringLiteral("notches"), notches}};
    if (hold) o.insert(QStringLiteral("hold"), true);
    const auto action = Action::fromJson(o);
    if (!action) return notches < 1 || notches > Action::maxNotches() ? tr("Scroll by 1 to %1 notches").arg(Action::maxNotches()) : tr("Unknown scroll direction: %1").arg(direction);
    callDaemon(QStringLiteral("SetButtonAction"), {button, QString::fromUtf8(QJsonDocument(action->toJson()).toJson(QJsonDocument::Compact))});
    return QString();
}

QString DaemonLink::setRunAction(int button, const QString &commandText)
{
    const auto action = Action::fromCommandText(commandText);
    if (!action) return Action::commandTextProblem(commandText);
    callDaemon(QStringLiteral("SetButtonAction"), {button, QString::fromUtf8(QJsonDocument(action->toJson()).toJson(QJsonDocument::Compact))});
    return QString();
}

QString DaemonLink::setRadialAction(int button, const QVariantList &slots, int slotCount, bool flick)
{
    QString problem;
    const auto action = RadialSpec::build(slots, slotCount, flick, &problem);
    if (!action) return problem;
    callDaemon(QStringLiteral("SetButtonAction"), {button, QString::fromUtf8(QJsonDocument(action->toJson()).toJson(QJsonDocument::Compact))});
    return QString();
}

QString DaemonLink::setMacroAction(int button, const QString &macroText)
{
    const auto action = Action::fromMacroText(macroText);
    if (!action) return Action::macroTextProblem(macroText);
    callDaemon(QStringLiteral("SetButtonAction"), {button, QString::fromUtf8(QJsonDocument(action->toJson()).toJson(QJsonDocument::Compact))});
    return QString();
}

QString DaemonLink::commandTextProblem(const QString &text) const { return Action::commandTextProblem(text); }
QString DaemonLink::macroTextProblem(const QString &text) const { return Action::macroTextProblem(text); }

void DaemonLink::clearButtonAction(int button) { callDaemon(QStringLiteral("ClearButtonAction"), {button}); }

QVariantMap DaemonLink::bridgeCommands() const { return jsonProperty(m_bridge, "BridgeCommands"); }
QVariantMap DaemonLink::bridgeButtonBindings() const { return jsonProperty(m_bridge, "BridgeButtonBindings"); }

void DaemonLink::setBridgeButton(const QString &application, const QString &context, int button, const QString &category, const QString &commandId)
{
    callDaemon(QStringLiteral("SetButtonBinding"), {application, context, button, category, commandId});
}
void DaemonLink::useSuggestedButtons(const QString &application)
{
    callDaemon(QStringLiteral("UseSuggestedButtons"), {application});
}
void DaemonLink::clearBridgeButton(const QString &application, const QString &context, int button)
{
    callDaemon(QStringLiteral("ClearButtonBinding"), {application, context, button});
}

QVariantList DaemonLink::joystickPresets()
{
    auto preset = [](const QString &label, const QString &name, int vendor, int product) {
        return QVariantMap{{QStringLiteral("label"), label}, {QStringLiteral("name"), name}, {QStringLiteral("vendor"), vendor}, {QStringLiteral("product"), product}};
    };
    return {preset(QStringLiteral("Logitech Attack 3"), QStringLiteral("Logitech Attack 3"), 0x046d, 0xc214),
            preset(QStringLiteral("Logitech Extreme 3D Pro"), QStringLiteral("Logitech Extreme 3D Pro"), 0x046d, 0xc215),
            preset(QStringLiteral("Thrustmaster T.16000M"), QStringLiteral("Thrustmaster T.16000M"), 0x044f, 0xb10a)};
}
void DaemonLink::setJoystickAllowed(bool allowed) { setDaemonProperty(QStringLiteral("JoystickAllowed"), allowed); }
void DaemonLink::setJoystickIdentity(const QString &name, int vendor, int product, int buttons)
{
    callDaemon(QStringLiteral("SetJoystickIdentity"), {name, vendor, product, buttons});
}

void DaemonLink::setBridgePanSpeed(double v) { setDaemonProperty(QStringLiteral("BridgePanSpeed"), v); }
void DaemonLink::setBridgeTurnSpeed(double v) { setDaemonProperty(QStringLiteral("BridgeTurnSpeed"), v); }
void DaemonLink::setBridgeZoomSpeed(double v) { setDaemonProperty(QStringLiteral("BridgeZoomSpeed"), v); }
void DaemonLink::setBridgeDeadZone(double v) { setDaemonProperty(QStringLiteral("BridgeDeadZone"), v); }
void DaemonLink::setBridgeCurve(double v) { setDaemonProperty(QStringLiteral("BridgeCurve"), v); }
void DaemonLink::setBridgeEnabled(bool on) { setDaemonProperty(QStringLiteral("BridgeEnabled"), on); }
void DaemonLink::setBridgeAllowedOrigins(const QStringList &origins) { setDaemonProperty(QStringLiteral("BridgeAllowedOrigins"), origins); }
void DaemonLink::setBridgeAllowedClients(const QStringList &names) { setDaemonProperty(QStringLiteral("BridgeAllowedClients"), names); }

void DaemonLink::callDaemon(const QString &method, const QVariantList &args)
{
    if (!m_running) return;
    QDBusMessage call = QDBusMessage::createMethodCall(m_service, Path, Iface, method);
    call.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    connect(w, &QDBusPendingCallWatcher::finished, w, &QObject::deleteLater);
}

void DaemonLink::resetBridgeAllowed()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!m_running) return;
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(QDBusMessage::createMethodCall(m_service, Path, Iface, QStringLiteral("ResetBridgeAllowed"))), this);
    connect(w, &QDBusPendingCallWatcher::finished, w, &QObject::deleteLater);
}

void DaemonLink::startPicking()
{
    if (m_picking || !m_running) return;
    m_picking = true;
    Q_EMIT pickingChanged();
}

void DaemonLink::cancelPicking()
{
    if (!m_picking) return;
    m_picking = false;
    Q_EMIT pickingChanged();
}

void DaemonLink::suspendProfiles(bool suspend, std::function<void(bool)> done)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!m_running || !bus.interface() || !bus.interface()->isServiceRegistered(m_service)) {
        QTimer::singleShot(0, this, [done] { if (done) done(false); });
        return;
    }
    QDBusMessage call = QDBusMessage::createMethodCall(m_service, Path, Iface, QStringLiteral("SuspendProfiles"));
    call << suspend;
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(call, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [done](QDBusPendingCallWatcher *self) {
        self->deleteLater();
        QDBusPendingReply<bool> r = *self;
        if (done) done(!r.isError() && r.value());
    });
}
