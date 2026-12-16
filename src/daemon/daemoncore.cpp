// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "daemoncore.h"
#include "deviceinfo.h"

#include <memory>

DaemonCore::DaemonCore(QObject *parent) : QObject(parent)
{
    m_retry.setInterval(2000);
    connect(&m_retry, &QTimer::timeout, this, &DaemonCore::tryConnect);
    connect(&m_client, &SpnavClient::connected, this, [this] {
        setConnected(true);
        refreshDevice();
    });
    connect(&m_client, &SpnavClient::disconnected, this, [this] {
        clearDevice();
        setConnected(false);
    });
    connect(&m_client, &SpnavClient::deviceChanged, this, [this] { refreshDevice(); });
    connect(&m_client, &SpnavClient::motion, this, [this](int x, int y, int z, int rx, int ry, int rz, int p) {
        if (!m_paused) Q_EMIT motion(x, y, z, rx, ry, rz, p);
    });
    connect(&m_client, &SpnavClient::button, this, [this](int b, bool pressed) {
        if (!m_paused) Q_EMIT button(b, pressed);
    });
    connect(&m_client, &SpnavClient::rawButton, this, [this](int b, bool pressed) {
        if (!m_paused) Q_EMIT rawButton(b, pressed);
    });
}

void DaemonCore::start()
{
    if (m_started) return;
    m_started = true;
    tryConnect();
    m_retry.start();
}

void DaemonCore::stop()
{
    m_started = false;
    m_retry.stop();
    m_client.disconnectFromDaemon();
}

void DaemonCore::reconnect()
{
    if (!m_started) return;
    m_client.disconnectFromDaemon();
    tryConnect();
}

void DaemonCore::tryConnect()
{
    if (m_started && !m_client.isConnected()) m_client.connectToDaemon(m_path);
}

void DaemonCore::setPaused(bool paused)
{
    if (m_paused == paused) return;
    m_paused = paused;
    Q_EMIT pausedChanged(paused);
}

void DaemonCore::setConnected(bool c)
{
    if (m_connected == c) return;
    m_connected = c;
    Q_EMIT connectedChanged(c);
}

void DaemonCore::clearDevice()
{
    ++m_refreshGen; // invalidate in-flight refreshes
    if (!m_hasDevice && m_name.isEmpty() && m_devPath.isEmpty()) return;
    m_hasDevice = false;
    m_name.clear();
    m_devPath.clear();
    m_axes = m_buttons = 0;
    m_usbVendor = m_usbProduct = 0;
    m_hidVersion.clear();
    Q_EMIT deviceInfoChanged();
}

void DaemonCore::refreshDevice()
{
    struct State { QString name, path; int axes = 0, buttons = 0, vendor = 0, product = 0; bool nameOk = false; int pending = 5; };
    auto st = std::make_shared<State>();
    const int gen = ++m_refreshGen;
    auto finish = [this, st, gen] {
        if (--st->pending > 0 || gen != m_refreshGen) return;
        // A failed name request right after connecting is more often a hiccup (a busy GUI thread,
        // spacenavd still reopening a reconnected device) than an absent device, so ask again a few times.
        if (!st->nameOk && m_client.isConnected() && m_nameRetries < 3) {
            ++m_nameRetries;
            QTimer::singleShot(400, this, [this, gen] { if (gen == m_refreshGen && m_client.isConnected()) refreshDevice(); });
        } else if (st->nameOk) {
            m_nameRetries = 0;
        }
        const bool had = m_hasDevice;
        const QString oldName = m_name, oldPath = m_devPath, oldHid = m_hidVersion;
        const int oldVendor = m_usbVendor, oldProduct = m_usbProduct;
        m_hasDevice = st->nameOk;
        m_name = st->nameOk ? st->name : QString();
        m_devPath = st->nameOk ? st->path : QString();
        m_axes = st->nameOk ? st->axes : 0;
        m_buttons = st->nameOk ? st->buttons : 0;
        m_usbVendor = st->nameOk ? st->vendor : 0;
        m_usbProduct = st->nameOk ? st->product : 0;
        m_hidVersion = st->nameOk ? DeviceInfo::hidVersion(m_devPath, m_sysInputRoot) : QString();
        if (had != m_hasDevice || oldName != m_name || oldPath != m_devPath || oldHid != m_hidVersion || oldVendor != m_usbVendor || oldProduct != m_usbProduct)
            Q_EMIT deviceInfoChanged();
    };
    m_client.requestString(Spnav::DevName, this, [st, finish](const SpnavStringResponse &r) {
        st->nameOk = r.ok;
        st->name = r.text;
        finish();
    });
    m_client.requestString(Spnav::DevPath, this, [st, finish](const SpnavStringResponse &r) {
        if (r.ok)
            st->path = r.text;
        finish();
    });
    m_client.request(Spnav::DevNAxes, {}, this, [st, finish](const SpnavResponse &r) {
        if (r.ok)
            st->axes = r.data[0];
        finish();
    });
    m_client.request(Spnav::DevUsbId, {}, this, [st, finish](const SpnavResponse &r) {
        if (r.ok) {
            st->vendor = r.data[0] & 0xffff;
            st->product = r.data[1] & 0xffff;
        }
        finish();
    });
    m_client.request(Spnav::DevNButtons, {}, this, [st, finish](const SpnavResponse &r) {
        if (r.ok)
            st->buttons = r.data[0];
        finish();
    });
}
