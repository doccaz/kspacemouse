// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "spnavclient.h"
#include "spnavconfig.h"

#include <QObject>
#include <QString>
#include <QTimer>

/// Headless heart of kspacemouse-daemon: keeps a connection to spacenavd alive, tracks the
/// attached device, and forwards input events unless paused. No KDE/GUI dependencies.
class DaemonCore : public QObject
{
    Q_OBJECT
public:
    explicit DaemonCore(QObject *parent = nullptr);

    void setSocketPath(const QString &path) { m_path = path; }
    void setSysInputRoot(const QString &path) { m_sysInputRoot = path; } ///< where the kernel's input class lives (tests point it elsewhere)
    void setReconnectInterval(int ms) { m_retry.setInterval(ms); }
    void start();
    void stop();
    void reconnect(); // drop the current connection and dial again immediately

    bool isConnected() const { return m_connected; }
    bool hasDevice() const { return m_hasDevice; }
    QString deviceName() const { return m_name; }
    QString devicePath() const { return m_devPath; }
    int numAxes() const { return m_axes; }
    int usbVendor() const { return m_usbVendor; }   ///< 0 when spacenavd cannot say (not a USB device)
    int usbProduct() const { return m_usbProduct; }
    QString hidVersion() const { return m_hidVersion; } ///< the kernel's, e.g. "0111"; empty when unknown
    int numButtons() const { return m_buttons; }
    bool isPaused() const { return m_paused; }
    void setPaused(bool paused);

    SpnavClient *client() { return &m_client; }
    SpnavConfig *config() { return &m_config; }

Q_SIGNALS:
    void connectedChanged(bool connected);
    void deviceInfoChanged();
    void pausedChanged(bool paused);
    void motion(int x, int y, int z, int rx, int ry, int rz, int period);
    void button(int bnum, bool pressed);
    void rawButton(int bnum, bool pressed);

private:
    void tryConnect();
    void refreshDevice();
    void setConnected(bool c);
    void clearDevice();

    SpnavClient m_client;
    SpnavConfig m_config{&m_client};
    QTimer m_retry;
    QString m_path;
    QString m_name, m_devPath, m_hidVersion;
    QString m_sysInputRoot = QStringLiteral("/sys/class/input");
    int m_usbVendor = 0, m_usbProduct = 0;
    int m_axes = 0, m_buttons = 0;
    int m_refreshGen = 0;
    int m_nameRetries = 0;
    bool m_started = false, m_connected = false, m_hasDevice = false, m_paused = false;
};
