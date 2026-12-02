// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "daemoncore.h"

#include <QDBusConnection>
#include <QObject>

/// Exposes DaemonCore on the session bus as org.kde.kspacemouse.Daemon at /KSpaceMouse.
class DaemonDBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kspacemouse.Daemon")
    Q_PROPERTY(bool Connected READ connected)
    Q_PROPERTY(bool HasDevice READ hasDevice)
    Q_PROPERTY(QString DeviceName READ deviceName)
    Q_PROPERTY(int NumAxes READ numAxes)
    Q_PROPERTY(int NumButtons READ numButtons)
    Q_PROPERTY(bool Paused READ paused WRITE setPaused)
public:
    explicit DaemonDBus(DaemonCore *core, QObject *parent = nullptr);
    /// Claims \a service and exports the object; false if the name is already owned.
    bool registerOn(const QDBusConnection &bus, const QString &service);
    /// Exports the object only; use when the bus name is already owned (e.g. by KDBusService).
    bool exportObject(const QDBusConnection &bus);

    bool connected() const { return m_core->isConnected(); }
    bool hasDevice() const { return m_core->hasDevice(); }
    QString deviceName() const { return m_core->deviceName(); }
    int numAxes() const { return m_core->numAxes(); }
    int numButtons() const { return m_core->numButtons(); }
    bool paused() const { return m_core->isPaused(); }
    void setPaused(bool p) { m_core->setPaused(p); }

public Q_SLOTS:
    Q_SCRIPTABLE void Reconnect() { m_core->reconnect(); }

private:
    void notify(const QVariantMap &changed);
    DaemonCore *m_core;
    QDBusConnection m_bus;
};
