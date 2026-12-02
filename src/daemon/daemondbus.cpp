// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "daemondbus.h"
#include "profileapplier.h"

#include <QDBusMessage>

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
