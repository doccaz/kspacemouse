// SPDX-License-Identifier: GPL-3.0-or-later
#include "fakespnavserver.h"

#include <cstring>

using namespace Spnav;

FakeSpnavServer::FakeSpnavServer(QObject *parent) : QObject(parent)
{
    connect(&m_server, &QLocalServer::newConnection, this, &FakeSpnavServer::onNewConnection);
}

bool FakeSpnavServer::listen()
{
    return m_dir.isValid() && m_server.listen(m_dir.filePath(QStringLiteral("spnav.sock")));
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
        if (protocolVersion > 0) {
            qint32 cmd = qint32(ReqTag | ChangeProto) | protocolVersion;
            m_client->write(reinterpret_cast<const char *>(&cmd), 4);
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
        if (s.first != req) continue;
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
    m_client->write(reinterpret_cast<const char *>(raw), PacketSize);
}

void FakeSpnavServer::setStringReply(quint32 req, const QByteArray &text) { m_strings.push_back({req, text}); }

void FakeSpnavServer::sendRaw(const Packet &p)
{
    if (m_client) m_client->write(reinterpret_cast<const char *>(p.data()), PacketSize);
}
void FakeSpnavServer::sendMotion(int x, int y, int z, int rx, int ry, int rz, int period)
{ sendRaw({UevMotion, x, y, z, rx, ry, rz, period}); }
void FakeSpnavServer::sendButton(int bnum, bool press)
{ sendRaw({press ? UevPress : UevRelease, bnum, 0, 0, 0, 0, 0, 0}); }
void FakeSpnavServer::sendDevice(int op, int id, int devType, int vid, int pid)
{ sendRaw({UevDev, op, id, devType, vid, pid, 0, 0}); }
void FakeSpnavServer::sendCfgEvent(int cfg) { sendRaw({UevCfg, cfg, 0, 0, 0, 0, 0, 0}); }
void FakeSpnavServer::dropClient() { if (m_client) m_client->disconnectFromServer(); }
