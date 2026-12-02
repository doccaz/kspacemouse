// SPDX-License-Identifier: GPL-3.0-or-later
// Minimal in-process spacenavd stand-in speaking the v1 client protocol over a unix socket.
#pragma once
#include "spnavprotocol.h"

#include <QLocalServer>
#include <QLocalSocket>
#include <QObject>
#include <QTemporaryDir>
#include <functional>
#include <vector>

class FakeSpnavServer : public QObject
{
    Q_OBJECT
public:
    struct Request { quint32 req; std::array<qint32, 7> data; };
    using Handler = std::function<std::array<qint32, 7>(const Request &)>;

    explicit FakeSpnavServer(QObject *parent = nullptr);
    bool listen();
    QString path() const { return m_server.fullServerName(); }

    int protocolVersion = 1;       // value echoed in handshake; 0 => never answer (old daemon)
    Handler handler;               // default: echo data, status 0
    std::vector<Request> requests; // everything received after the handshake

    void sendMotion(int x, int y, int z, int rx, int ry, int rz, int period = 16);
    void sendButton(int bnum, bool press);
    void sendDevice(int op, int id, int devType, int vid, int pid);
    void sendCfgEvent(int cfg);
    void sendRaw(const Spnav::Packet &p);
    /// Reply to the next request with string chunks (what spacenavd does for DEV_NAME etc).
    void setStringReply(quint32 req, const QByteArray &text);
    void dropClient();
    bool hasClient() const { return m_client != nullptr; }

private:
    void onNewConnection();
    void onReadyRead();
    void reply(quint32 req, const std::array<qint32, 7> &d);

    QTemporaryDir m_dir;
    QLocalServer m_server;
    QLocalSocket *m_client = nullptr;
    QByteArray m_buf;
    bool m_handshakeDone = false;
    std::vector<std::pair<quint32, QByteArray>> m_strings;
};
