// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "daemondbus.h"
#include "actionengine.h"
#include "bridgeservice.h"
#include "joystickmanager.h"
#include "profileapplier.h"

#include <QDBusMessage>
#include <QJsonDocument>

static const char *ObjectPath = "/KSpaceMouse";
static const char *Iface = "org.kde.kspacemouse.Daemon";

DaemonDBus::DaemonDBus(DaemonCore *core, QObject *parent)
    : QObject(parent), m_core(core), m_bus(QStringLiteral("unconnected"))
{
    m_suspendTimer.setSingleShot(true);
    m_suspendTimer.setInterval(15000);
    connect(&m_suspendTimer, &QTimer::timeout, this, [this] { if (m_applier) m_applier->setSuspended(false); });
    connect(core, &DaemonCore::connectedChanged, this, [this](bool c) { notify({{QStringLiteral("Connected"), c}}); });
    connect(core, &DaemonCore::pausedChanged, this, [this](bool p) { notify({{QStringLiteral("Paused"), p}}); });
    connect(core, &DaemonCore::deviceInfoChanged, this, [this] {
        notify({{QStringLiteral("HasDevice"), hasDevice()}, {QStringLiteral("DeviceName"), deviceName()},
                {QStringLiteral("NumAxes"), numAxes()}, {QStringLiteral("NumButtons"), numButtons()}});
    });
}

bool DaemonDBus::exportObject(const QDBusConnection &bus)
{
    m_bus = bus;
    return m_bus.registerObject(QString::fromLatin1(ObjectPath), this,
                                QDBusConnection::ExportScriptableProperties | QDBusConnection::ExportScriptableSlots);
}

bool DaemonDBus::registerOn(const QDBusConnection &bus, const QString &service)
{
    QDBusConnection b = bus;
    if (!b.registerService(service)) return false;
    if (!exportObject(bus)) {
        b.unregisterService(service);
        return false;
    }
    return true;
}

void DaemonDBus::notify(const QVariantMap &changed)
{
    if (!m_bus.isConnected()) return;
    QDBusMessage sig = QDBusMessage::createSignal(QString::fromLatin1(ObjectPath),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
    sig << QString::fromLatin1(Iface) << changed << QStringList();
    m_bus.send(sig);
}

void DaemonDBus::setProfileEngine(ProfileEngine *engine)
{
    m_engine = engine;
    if (!engine) return;
    connect(engine, &ProfileEngine::activeProfileChanged, this,
            [this](const QString &id) { notify({{QStringLiteral("ActiveProfile"), id}}); });
    connect(engine, &ProfileEngine::activeWindowChanged, this,
            [this] { notify({{QStringLiteral("ActiveWindow"), activeWindow()}}); });
}

QStringList DaemonDBus::activeWindow() const
{
    if (!m_engine) return {};
    const WindowInfo w = m_engine->activeWindow();
    return {w.appId, w.windowClass, w.title};
}

void DaemonDBus::ActiveWindowChanged(const QString &appId, const QString &windowClass, const QString &title)
{
    if (m_engine) m_engine->setActiveWindow({appId, windowClass, title});
}

bool DaemonDBus::SuspendProfiles(bool suspend)
{
    if (!m_applier) return false;
    if (suspend) m_suspendTimer.start(); else m_suspendTimer.stop();
    if (!calledFromDBus()) { m_applier->setSuspended(suspend); return true; }
    // Answer only once the daemon has finished writing, so the caller can rely on the result.
    setDelayedReply(true);
    const QDBusMessage reply = message().createReply(true);
    const QDBusConnection bus = connection();
    auto *conn = new QMetaObject::Connection;
    *conn = connect(m_applier, &ProfileApplier::idle, this, [bus, reply, conn]() mutable {
        QObject::disconnect(*conn);
        delete conn;
        bus.send(reply);
    });
    m_applier->setSuspended(suspend);
    return true; // ignored: the reply is delayed
}

void DaemonDBus::setBridgeService(BridgeService *bridge)
{
    if (m_bridge) disconnect(m_bridge, nullptr, this, nullptr);
    m_bridge = bridge;
    if (!bridge) return;
    connect(bridge, &BridgeService::changed, this, [this] {
        notify({{QStringLiteral("BridgeEnabled"), bridgeEnabled()},
                {QStringLiteral("BridgeState"), bridgeState()},
                {QStringLiteral("BridgeError"), bridgeError()},
                {QStringLiteral("BridgeUrl"), bridgeUrl()},
                {QStringLiteral("BridgeClients"), bridgeClients()},
                {QStringLiteral("BridgeActiveClients"), bridgeActiveClients()},
                {QStringLiteral("BridgeAllowedOrigins"), bridgeAllowedOrigins()},
                {QStringLiteral("BridgeAllowedClients"), bridgeAllowedClients()},
                {QStringLiteral("BridgeSuggestedApps"), bridgeSuggestedApps()},
                {QStringLiteral("BridgeCommands"), bridgeCommands()},
                {QStringLiteral("BridgeButtonBindings"), bridgeButtonBindings()},
                {QStringLiteral("BridgePanSpeed"), bridgePanSpeed()},
                {QStringLiteral("BridgeTurnSpeed"), bridgeTurnSpeed()},
                {QStringLiteral("BridgeDeadZone"), bridgeDeadZone()},
                {QStringLiteral("BridgeCurve"), bridgeCurve()},
                {QStringLiteral("BridgeZoomSpeed"), bridgeZoomSpeed()}});
    });
}

void DaemonDBus::setJoystickManager(JoystickManager *joystick)
{
    if (m_joystick) disconnect(m_joystick, nullptr, this, nullptr);
    m_joystick = joystick;
    if (!joystick) return;
    connect(joystick, &JoystickManager::changed, this, [this] {
        notify({{QStringLiteral("JoystickAllowed"), joystickAllowed()},
                {QStringLiteral("JoystickActive"), joystickActive()},
                {QStringLiteral("JoystickError"), joystickError()},
                {QStringLiteral("JoystickName"), joystickName()},
                {QStringLiteral("JoystickVendor"), joystickVendor()},
                {QStringLiteral("JoystickProduct"), joystickProduct()},
                {QStringLiteral("JoystickButtons"), joystickButtons()}});
    });
}

bool DaemonDBus::joystickAllowed() const { return m_joystick && m_joystick->allowed(); }
void DaemonDBus::setJoystickAllowed(bool allowed) { if (m_joystick) m_joystick->setAllowed(allowed); }
bool DaemonDBus::joystickActive() const { return m_joystick && m_joystick->active(); }
QString DaemonDBus::joystickError() const { return m_joystick ? m_joystick->error() : QString(); }
QString DaemonDBus::joystickName() const { return m_joystick ? m_joystick->identity().name : QString(); }
int DaemonDBus::joystickVendor() const { return m_joystick ? int(m_joystick->identity().vendor) : 0; }
int DaemonDBus::joystickProduct() const { return m_joystick ? int(m_joystick->identity().product) : 0; }
int DaemonDBus::joystickButtons() const { return m_joystick ? m_joystick->identity().buttons : 0; }

bool DaemonDBus::SetJoystickIdentity(const QString &name, int vendor, int product, int buttons)
{
    if (!m_joystick) return false;
    if (vendor < 0 || vendor > 0xffff || product < 0 || product > 0xffff || buttons < 1 || buttons > JoystickIdentity::MaxButtons) return false;
    JoystickIdentity id = m_joystick->identity();
    id.name = name;
    id.vendor = quint16(vendor);
    id.product = quint16(product);
    id.buttons = buttons;
    m_joystick->setIdentity(id);
    return true;
}

bool DaemonDBus::bridgeEnabled() const { return m_bridge && m_bridge->enabled(); }
void DaemonDBus::setBridgeEnabled(bool on) { if (m_bridge) m_bridge->setEnabled(on); }
QString DaemonDBus::bridgeState() const { return m_bridge ? m_bridge->stateName() : QStringLiteral("unavailable"); }
QString DaemonDBus::bridgeError() const { return m_bridge ? m_bridge->error() : QString(); }
QString DaemonDBus::bridgeUrl() const { return m_bridge ? m_bridge->url() : QString(); }
QStringList DaemonDBus::bridgeClients() const { return m_bridge ? m_bridge->clientNames() : QStringList(); }
int DaemonDBus::bridgeActiveClients() const { return m_bridge ? m_bridge->activeClientCount() : 0; }
QStringList DaemonDBus::bridgeAllowedOrigins() const { return m_bridge ? m_bridge->allowedOrigins() : QStringList(); }
void DaemonDBus::setBridgeAllowedOrigins(const QStringList &o) { if (m_bridge) m_bridge->setAllowedOrigins(o); }
QStringList DaemonDBus::bridgeAllowedClients() const { return m_bridge ? m_bridge->allowedClients() : QStringList(); }
void DaemonDBus::setBridgeAllowedClients(const QStringList &n) { if (m_bridge) m_bridge->setAllowedClients(n); }
void DaemonDBus::ResetBridgeAllowed() { if (m_bridge) m_bridge->resetAllowed(); }

double DaemonDBus::bridgePanSpeed() const { return m_bridge ? m_bridge->feel().pan : 1.0; }
double DaemonDBus::bridgeTurnSpeed() const { return m_bridge ? m_bridge->feel().turn : 1.0; }
double DaemonDBus::bridgeZoomSpeed() const { return m_bridge ? m_bridge->feel().zoom : 1.0; }
double DaemonDBus::bridgeDeadZone() const { return m_bridge ? m_bridge->baseResponse().deadZone : 0.0; }
double DaemonDBus::bridgeCurve() const { return m_bridge ? m_bridge->baseResponse().curve : 1.0; }
void DaemonDBus::setBridgeDeadZone(double v) { if (m_bridge) { auto r = m_bridge->baseResponse(); r.deadZone = v; m_bridge->setBaseResponse(r); } }
void DaemonDBus::setBridgeCurve(double v) { if (m_bridge) { auto r = m_bridge->baseResponse(); r.curve = v; m_bridge->setBaseResponse(r); } }
void DaemonDBus::setBridgePanSpeed(double v) { if (m_bridge) { auto f = m_bridge->feel(); f.pan = v; m_bridge->setFeel(f); } }
void DaemonDBus::setBridgeTurnSpeed(double v) { if (m_bridge) { auto f = m_bridge->feel(); f.turn = v; m_bridge->setFeel(f); } }
void DaemonDBus::setBridgeZoomSpeed(double v) { if (m_bridge) { auto f = m_bridge->feel(); f.zoom = v; m_bridge->setFeel(f); } }

QString DaemonDBus::bridgeCommands() const
{
    return QString::fromUtf8(QJsonDocument(m_bridge ? m_bridge->commands() : QJsonObject()).toJson(QJsonDocument::Compact));
}
QString DaemonDBus::bridgeButtonBindings() const
{
    return QString::fromUtf8(QJsonDocument(m_bridge ? m_bridge->buttonBindings().toJson() : QJsonObject()).toJson(QJsonDocument::Compact));
}
bool DaemonDBus::SetButtonBinding(const QString &app, const QString &context, int button, const QString &category, const QString &commandId)
{
    return m_bridge && m_bridge->setButton(app, context, button, CommandRef{category, commandId});
}
bool DaemonDBus::ClearButtonBinding(const QString &app, const QString &context, int button)
{
    return m_bridge && m_bridge->clearButton(app, context, button);
}

QStringList DaemonDBus::bridgeSuggestedApps() const { return m_bridge ? BridgeService::suggestedApplications() : QStringList(); }
bool DaemonDBus::UseSuggestedButtons(const QString &application) { return m_bridge && m_bridge->useSuggestedButtons(application); }

void DaemonDBus::setActionEngine(ActionEngine *engine)
{
    if (m_actions) disconnect(m_actions, nullptr, this, nullptr);
    m_actions = engine;
    if (!engine) return;
    connect(engine, &ActionEngine::changed, this, [this] {
        notify({{QStringLiteral("ButtonActions"), buttonActions()}, {QStringLiteral("ActionsError"), actionsError()}, {QStringLiteral("ActionsAvailable"), actionsAvailable()}});
    });
}

QString DaemonDBus::buttonActions() const
{
    return QString::fromUtf8(QJsonDocument(m_actions ? m_actions->bindings().toJson() : QJsonObject()).toJson(QJsonDocument::Compact));
}
QString DaemonDBus::actionsError() const { return m_actions ? m_actions->error() : QString(); }

bool DaemonDBus::SetButtonAction(int button, const QString &actionJson)
{
    if (!m_actions) return false;
    const QJsonDocument doc = QJsonDocument::fromJson(actionJson.toUtf8());
    if (!doc.isObject()) return false;
    const auto action = Action::fromJson(doc.object());
    return action && m_actions->setAction(button, *action);
}
bool DaemonDBus::ClearButtonAction(int button) { return m_actions && m_actions->clearAction(button); }
