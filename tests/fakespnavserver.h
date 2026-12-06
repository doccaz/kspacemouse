// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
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
    void stopListening(); // close the socket and drop the client (daemon "goes away")
    QString path() const { return m_server.fullServerName(); }

    int eventsBeforeHandshake = 0; // motion packets the daemon streams to a new client ahead of the reply
    int replyDelayMs = 0;          // delay before answering any request
    int handshakeDelayMs = 0;      // delay before answering the handshake
    int protocolVersion = 1;       // value echoed in handshake; 0 => never answer (old daemon)
    Handler handler;               // default: echo data, status 0
    std::vector<Request> requests; // everything received after the handshake

    /// In-memory emulation of spacenavd's config requests (G*/S*CFG_*, save/reset, device queries).
    struct ConfigModel {
        float sens = 1.0f;
        std::array<float, 6> axisSens{1, 1, 1, 1, 1, 1};
        std::array<int, 6> deadzone{2, 2, 2, 2, 2, 2};
        std::array<int, 6> invert{};
        std::array<int, 6> axisMap{0, 1, 2, 3, 4, 5};
        std::array<int, 64> bnMap{};
        std::array<int, 64> bnAction{};
        std::array<int, 64> kbMap{};
        int swapYZ = 0, led = 1, grab = 1, repeat = 250;
        int nAxes = 6, nButtons = 2;
        int usbVendor = 0, usbProduct = 0; // 0: answer DevUsbId with status -1, like a non-USB device
        int saves = 0, resets = 0, restores = 0;
        quint32 failReq = 0; // answer this request with status -1
    };
    ConfigModel config;
    void useConfigModel();

    void sendMotion(int x, int y, int z, int rx, int ry, int rz, int period = 16);
    void sendButton(int bnum, bool press);
    void sendRawAxis(int idx, int value);     // one axis of the device, before sensitivity and dead zone
    void sendRawButton(int bnum, bool press); // physical press, reported even when spacenavd consumes it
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
