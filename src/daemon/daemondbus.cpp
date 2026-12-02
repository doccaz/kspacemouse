// SPDX-License-Identifier: GPL-3.0-or-later
#include "daemondbus.h"

#include <QDBusMessage>

static const char *ObjectPath = "/KSpaceMouse";
static const char *Iface = "org.kde.kspacemouse.Daemon";

DaemonDBus::DaemonDBus(DaemonCore *core, QObject *parent)
    : QObject(parent), m_core(core), m_bus(QStringLiteral("unconnected"))
{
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
