// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "fakespnavserver.h"

#include <QTimer>

#include <cstring>

using namespace Spnav;

FakeSpnavServer::FakeSpnavServer(QObject *parent) : QObject(parent)
{
    connect(&m_server, &QLocalServer::newConnection, this, &FakeSpnavServer::onNewConnection);
}

bool FakeSpnavServer::listen()
{
    if (!m_dir.isValid()) return false;
    const QString p = m_dir.filePath(QStringLiteral("spnav.sock"));
    QLocalServer::removeServer(p);
    return m_server.listen(p);
}

void FakeSpnavServer::stopListening()
{
    m_server.close();
    dropClient();
}

void FakeSpnavServer::onNewConnection()
{
    m_client = m_server.nextPendingConnection();
    m_client->setParent(this);
    m_buf.clear();
    m_handshakeDone = false;
    connect(m_client, &QLocalSocket::readyRead, this, &FakeSpnavServer::onReadyRead);
    QLocalSocket *sock = m_client;
    connect(sock, &QLocalSocket::disconnected, this, [this, sock] {
        if (m_client == sock) m_client = nullptr;
        sock->deleteLater();
    });
}

void FakeSpnavServer::onReadyRead()
{
    auto *sock = qobject_cast<QLocalSocket *>(sender());
    if (!sock || sock != m_client) return; // stale connection from a previous test
    m_buf += m_client->readAll();
    if (!m_handshakeDone) {
        if (m_buf.size() < 4) return;
        m_handshakeDone = true; // first 4 bytes are the protocol-change cmd
        m_buf.remove(0, 4);
        for (int i = 0; i < eventsBeforeHandshake; ++i) sendMotion(i + 1, 0, 0, 0, 0, 0, 16);
        if (protocolVersion > 0) {
            qint32 cmd = qint32(ReqTag | ChangeProto) | protocolVersion;
            QLocalSocket *sock = m_client;
            auto reply = [sock, cmd] { sock->write(reinterpret_cast<const char *>(&cmd), 4); sock->flush(); };
            if (handshakeDelayMs > 0) QTimer::singleShot(handshakeDelayMs, sock, reply);
            else reply();
        }
    }
    while (m_buf.size() >= PacketSize) {
        qint32 raw[8];
        std::memcpy(raw, m_buf.constData(), PacketSize);
        m_buf.remove(0, PacketSize);
        Request r;
        r.req = quint32(raw[0]) & ~ReqTag;
        for (int i = 0; i < 7; ++i) r.data[i] = raw[i + 1];
        requests.push_back(r);
        reply(r.req, handler ? handler(r) : r.data);
    }
}

void FakeSpnavServer::reply(quint32 req, const std::array<qint32, 7> &d)
{
    for (const auto &s : m_strings) {
        if (s.first != req || d[6] < 0) continue; // a failing handler status wins over a string reply
        QByteArray text = s.second;
        if (text.isEmpty()) return; // test hook: stay silent
        int remaining = text.size();
        bool first = true;
        qint32 raw[8] = {};
        do {
            std::memset(raw, 0, sizeof raw);
            raw[0] = qint32(ReqTag | req);
            std::memcpy(&raw[1], text.constData() + (s.second.size() - remaining),
                        std::min(remaining, StrChunkSize));
            raw[7] = remaining | (first ? 0 : StrContBit);
            m_client->write(reinterpret_cast<const char *>(raw), PacketSize);
            remaining -= StrChunkSize;
            first = false;
        } while (remaining > 0);
        return;
    }
    qint32 raw[8];
    raw[0] = qint32(ReqTag | req);
    for (int i = 0; i < 7; ++i) raw[i + 1] = d[i];
    QLocalSocket *sock = m_client;
    QByteArray bytes(reinterpret_cast<const char *>(raw), PacketSize);
    auto send = [sock, bytes] { sock->write(bytes); sock->flush(); }; // on the wire now, as the real daemon does
    if (replyDelayMs > 0) QTimer::singleShot(replyDelayMs, sock, send);
    else send();
}

void FakeSpnavServer::setStringReply(quint32 req, const QByteArray &text)
{
    for (auto &s : m_strings) if (s.first == req) { s.second = text; return; }
    m_strings.push_back({req, text});
}

void FakeSpnavServer::sendRaw(const Packet &p)
{
    if (m_client) m_client->write(reinterpret_cast<const char *>(p.data()), PacketSize);
}
void FakeSpnavServer::sendMotion(int x, int y, int z, int rx, int ry, int rz, int period)
{ sendRaw({UevMotion, x, y, z, rx, ry, rz, period}); }
void FakeSpnavServer::sendButton(int bnum, bool press)
{ sendRaw({press ? UevPress : UevRelease, bnum, 0, 0, 0, 0, 0, 0}); }
void FakeSpnavServer::sendRawAxis(int idx, int value)
{ sendRaw({UevRawAxis, idx, value, 0, 0, 0, 0, 0}); }
void FakeSpnavServer::sendRawButton(int bnum, bool press)
{ sendRaw({UevRawButton, bnum, press ? 1 : 0, 0, 0, 0, 0, 0}); }
void FakeSpnavServer::sendDevice(int op, int id, int devType, int vid, int pid)
{ sendRaw({UevDev, op, id, devType, vid, pid, 0, 0}); }
void FakeSpnavServer::sendCfgEvent(int cfg) { sendRaw({UevCfg, cfg, 0, 0, 0, 0, 0, 0}); }
void FakeSpnavServer::dropClient() { if (m_client) m_client->disconnectFromServer(); }

static qint32 f2i(float f) { qint32 v; std::memcpy(&v, &f, 4); return v; }
static float i2f(qint32 v) { float f; std::memcpy(&f, &v, 4); return f; }

void FakeSpnavServer::useConfigModel()
{
    handler = [this](const Request &r) {
        std::array<qint32, 7> o{};
        const auto &d = r.data;
        auto bad = [&] { o[6] = -1; return o; };
        if (r.req == config.failReq) return bad();
        auto inRange = [](int v, int n) { return v >= 0 && v < n; };
        switch (r.req) {
        case GcfgSens: o[0] = f2i(config.sens); break;
        case ScfgSens: config.sens = i2f(d[0]); break;
        case GcfgSensAxis: for (int i = 0; i < 6; ++i) o[i] = f2i(config.axisSens[i]); break;
        case ScfgSensAxis: for (int i = 0; i < 6; ++i) config.axisSens[i] = i2f(d[i]); break;
        case GcfgDeadzone: if (!inRange(d[0], 6)) return bad(); o[0] = d[0]; o[1] = config.deadzone[d[0]]; break;
        case ScfgDeadzone: if (!inRange(d[0], 6)) return bad(); config.deadzone[d[0]] = d[1]; break;
        case GcfgInvert: for (int i = 0; i < 6; ++i) o[i] = config.invert[i]; break;
        case ScfgInvert: for (int i = 0; i < 6; ++i) config.invert[i] = d[i]; break;
        case GcfgAxisMap: if (!inRange(d[0], 6)) return bad(); o[0] = d[0]; o[1] = config.axisMap[d[0]]; break;
        case ScfgAxisMap: if (!inRange(d[0], 6)) return bad(); config.axisMap[d[0]] = d[1]; break;
        case GcfgBnMap: if (!inRange(d[0], 64)) return bad(); o[0] = d[0]; o[1] = config.bnMap[d[0]]; break;
        case ScfgBnMap: if (!inRange(d[0], 64)) return bad(); config.bnMap[d[0]] = d[1]; break;
        case GcfgBnAction: if (!inRange(d[0], 64)) return bad(); o[0] = d[0]; o[1] = config.bnAction[d[0]]; break;
        case ScfgBnAction: if (!inRange(d[0], 64)) return bad(); config.bnAction[d[0]] = d[1]; break;
        case GcfgKbMap: if (!inRange(d[0], 64)) return bad(); o[0] = d[0]; o[1] = config.kbMap[d[0]]; break;
        case ScfgKbMap: if (!inRange(d[0], 64)) return bad(); config.kbMap[d[0]] = d[1]; break;
        case GcfgSwapYZ: o[0] = config.swapYZ; break;
        case ScfgSwapYZ: config.swapYZ = d[0]; break;
        case GcfgLed: o[0] = config.led; break;
        case ScfgLed: config.led = d[0]; break;
        case GcfgGrab: o[0] = config.grab; break;
        case ScfgGrab: config.grab = d[0]; break;
        case GcfgRepeat: o[0] = config.repeat; break;
        case ScfgRepeat: config.repeat = d[0]; break;
        case DevName: case DevPath: break; // payload comes from setStringReply()
        case DevNAxes: o[0] = config.nAxes; break;
        case DevNButtons: o[0] = config.nButtons; break;
        case DevUsbId:
            if (!config.usbVendor || !config.usbProduct) return bad();
            o[0] = config.usbVendor;
            o[1] = config.usbProduct;
            break;
        case CfgSave: ++config.saves; break;
        case CfgRestore: ++config.restores; break;
        case CfgReset: {
            ConfigModel fresh;
            fresh.saves = config.saves;
            fresh.resets = config.resets + 1;
            fresh.restores = config.restores;
            config = fresh;
            break;
        }
        default: return bad();
        }
        return o;
    };
}
