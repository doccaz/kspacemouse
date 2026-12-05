// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "spnavclient.h"

#include <QFileInfo>
#include <QStandardPaths>
#include <cstring>

using namespace Spnav;

SpnavClient::SpnavClient(QObject *parent) : QObject(parent)
{
    m_handshakeTimer.setSingleShot(true);
    m_handshakeTimer.setInterval(300);
    m_timeoutTimer.setInterval(50);

    connect(&m_sock, &QLocalSocket::connected, this, [this] {
        m_handshaking = true;
        const qint32 cmd = qint32(ReqTag | ChangeProto) | MaxProtocolVersion;
        m_sock.write(reinterpret_cast<const char *>(&cmd), sizeof cmd);
        m_handshakeTimer.start();
    });
    connect(&m_handshakeTimer, &QTimer::timeout, this, [this] {
        if (!m_handshaking) return;
        // A stalled event loop can fire this timer before the reply is read: prefer real data.
        // waitForReadyRead(0) polls the fd, which bytesAvailable() would not do.
        if (m_sock.bytesAvailable() < 4) m_sock.waitForReadyRead(0);
        if (!m_handshaking) return; // the reply was handled through readyRead
        if (m_sock.bytesAvailable() >= 4) { onReadyRead(); return; }
        // Old daemon: it never answers the protocol-change packet. Continue with v0 (events only).
        m_handshaking = false;
        m_proto = 0;
        m_ready = true;
        Q_EMIT connected();
    });
    connect(&m_sock, &QLocalSocket::readyRead, this, &SpnavClient::onReadyRead);
    connect(&m_sock, &QLocalSocket::disconnected, this, &SpnavClient::onSocketError);
    connect(&m_sock, &QLocalSocket::errorOccurred, this, [this] {
        if (m_sock.state() == QLocalSocket::UnconnectedState) onSocketError();
    });
    connect(&m_timeoutTimer, &QTimer::timeout, this, [this] {
        while (!m_pending.empty() && m_pending.front().age.hasExpired(m_timeoutMs)) {
            Pending p = std::move(m_pending.front());
            m_pending.pop_front();
            finish(p, {});
        }
        if (m_pending.empty()) m_timeoutTimer.stop();
    });
}

SpnavClient::~SpnavClient()
{
    // m_pending is destroyed before m_sock; stop the socket's signals reaching us first.
    m_sock.disconnect(this);
    m_handshakeTimer.stop();
    m_timeoutTimer.stop();
    m_ready = false;
    failAllPending();
}

void SpnavClient::connectToDaemon(const QString &path)
{
    if (m_sock.state() != QLocalSocket::UnconnectedState) return;
    m_buf.clear();
    m_proto = 0;
    QString target = path;
    if (target.isEmpty()) {
        const QString xdg = qEnvironmentVariable("XDG_RUNTIME_DIR");
        const QString user = xdg + QStringLiteral("/spnav.sock");
        target = (!xdg.isEmpty() && QFileInfo::exists(user)) ? user : QStringLiteral("/var/run/spnav.sock");
    }
    m_sock.connectToServer(target);
}

void SpnavClient::disconnectFromDaemon()
{
    m_handshakeTimer.stop();
    m_sock.abort();
    onSocketError();
}

void SpnavClient::onSocketError()
{
    m_handshakeTimer.stop();
    const bool wasReady = m_ready;
    m_ready = false;
    m_handshaking = false;
    failAllPending();
    if (wasReady) Q_EMIT disconnected();
}

void SpnavClient::onReadyRead()
{
    m_buf += m_sock.readAll();
    if (m_handshaking) {
        // spacenavd starts streaming device events to a new client at once, so with the puck moving
        // whole 32-byte packets can precede the 4-byte reply. Tell them apart by the reply's tag.
        qint32 cmd = 0;
        bool gotReply = false;
        while (!gotReply) {
            if (m_buf.size() < 4) return;
            std::memcpy(&cmd, m_buf.constData(), 4);
            if ((quint32(cmd) & ~0xffu) == (ReqTag | ChangeProto)) {
                m_buf.remove(0, 4);
                gotReply = true;
            } else {
                if (m_buf.size() < PacketSize) return; // wait for the rest of the event packet
                Packet p;
                std::memcpy(p.data(), m_buf.constData(), PacketSize);
                m_buf.remove(0, PacketSize);
                handlePacket(p);
            }
        }
        m_handshakeTimer.stop();
        m_handshaking = false;
        m_proto = cmd & 0xff;
        m_ready = true;
        // The default mask omits raw buttons and config-change notifications.
        sendEventMask();
        Q_EMIT connected();
    }
    while (m_buf.size() >= PacketSize) {
        Packet p;
        std::memcpy(p.data(), m_buf.constData(), PacketSize);
        m_buf.remove(0, PacketSize);
        handlePacket(p);
    }
}

void SpnavClient::handlePacket(const Packet &p)
{
    if (quint32(p[0]) >= ReqTag) { // response
        if (m_pending.empty() || (quint32(p[0]) & ~ReqTag) != m_pending.front().req) return;
        Pending &pend = m_pending.front();
        std::array<qint32, 7> d;
        for (int i = 0; i < 7; ++i) d[i] = p[i + 1];

        if (pend.scb) { // string transfer: accumulate chunks until the remaining length hits 0
            if (d[6] < 0) { Pending done = std::move(pend); m_pending.pop_front(); finish(done, {}); return; }
            const int rem = d[6] & 0xffff;
            if (!(d[6] & StrContBit) || pend.expect < 0) pend.expect = rem, pend.str.clear();
            if (rem != pend.expect) { Pending done = std::move(pend); m_pending.pop_front(); finish(done, {}); return; }
            const int n = qMin(rem, StrChunkSize);
            pend.str.append(reinterpret_cast<const char *>(d.data()), n);
            pend.expect -= n;
            if (pend.expect > 0) return;
            Pending done = std::move(pend);
            m_pending.pop_front();
            if (done.hasContext && !done.context) return;
            done.scb({true, QString::fromLatin1(done.str)});
        } else {
            Pending done = std::move(pend);
            m_pending.pop_front();
            SpnavResponse r;
            r.data = d;
            r.ok = d[6] >= 0;
            finish(done, r);
        }
        if (m_pending.empty()) m_timeoutTimer.stop();
        return;
    }

    switch (p[0]) {
    case UevMotion: Q_EMIT motion(p[1], p[2], p[3], p[4], p[5], p[6], p[7]); break;
    case UevPress: Q_EMIT button(p[1], true); break;
    case UevRelease: Q_EMIT button(p[1], false); break;
    case UevRawAxis: Q_EMIT rawAxis(p[1], p[2]); break;
    case UevRawButton: Q_EMIT rawButton(p[1], p[2] != 0); break;
    case UevDev: Q_EMIT deviceChanged(p[1], p[3], p[4], p[5]); break;
    case UevCfg: Q_EMIT configChanged(p[1]); break;
    default: break;
    }
}

void SpnavClient::finish(Pending &p, const SpnavResponse &r)
{
    if (p.hasContext && !p.context) return;
    if (p.scb) p.scb({false, {}});
    else if (p.cb) p.cb(r);
}

void SpnavClient::failAllPending()
{
    std::deque<Pending> pend;
    pend.swap(m_pending); // callbacks may issue new requests, so leave m_pending valid and empty
    m_timeoutTimer.stop();
    for (auto &p : pend) finish(p, {});
}

void SpnavClient::sendPacket(quint32 req, const std::array<qint32, 7> &data)
{
    qint32 raw[8];
    raw[0] = qint32(ReqTag | req);
    for (int i = 0; i < 7; ++i) raw[i + 1] = data[i];
    m_sock.write(reinterpret_cast<const char *>(raw), PacketSize);
}

void SpnavClient::request(quint32 req, const std::array<qint32, 7> &data, QObject *context, Callback cb)
{
    Pending p{req, context, context != nullptr, std::move(cb), {}, {}, -1, {}};
    if (!m_ready || m_proto < 1) {
        // Queue the failure so callers always get an asynchronous callback.
        QTimer::singleShot(0, context ? context : this, [p = std::move(p), this]() mutable { finish(p, {}); });
        return;
    }
    p.age.start();
    m_pending.push_back(std::move(p));
    if (!m_timeoutTimer.isActive()) m_timeoutTimer.start();
    sendPacket(req, data);
}

void SpnavClient::requestString(quint32 req, QObject *context, StringCallback cb)
{
    Pending p{req, context, context != nullptr, {}, std::move(cb), {}, -1, {}};
    if (!m_ready || m_proto < 1) {
        QTimer::singleShot(0, context ? context : this, [p = std::move(p), this]() mutable { finish(p, {}); });
        return;
    }
    p.age.start();
    m_pending.push_back(std::move(p));
    if (!m_timeoutTimer.isActive()) m_timeoutTimer.start();
    sendPacket(req, {});
}

void SpnavClient::sendEventMask()
{
    qint32 mask = EvMotion | EvButton | EvDev | EvCfg | EvRawButton;
    if (m_rawAxis) mask |= EvRawAxis;
    request(SetEvMask, {mask, 0, 0, 0, 0, 0, 0}, this, [](const SpnavResponse &) {});
}

void SpnavClient::setRawAxisEnabled(bool on)
{
    if (on == m_rawAxis) return;
    m_rawAxis = on;
    if (m_ready) sendEventMask();
}
