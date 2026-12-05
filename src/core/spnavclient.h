// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "spnavprotocol.h"

#include <QByteArray>
#include <QLocalSocket>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <deque>
#include <functional>

struct SpnavResponse {
    bool ok = false;                 // transport succeeded and daemon status >= 0
    std::array<qint32, 7> data{};    // data[6] is the daemon status
};

struct SpnavStringResponse {
    bool ok = false;
    QString text;
};

/// Asynchronous client for the spacenavd unix-socket protocol (v1).
class SpnavClient : public QObject
{
    Q_OBJECT
public:
    using Callback = std::function<void(const SpnavResponse &)>;
    using StringCallback = std::function<void(const SpnavStringResponse &)>;

    explicit SpnavClient(QObject *parent = nullptr);
    ~SpnavClient() override;

    /// Connect to \a path; if empty, try $XDG_RUNTIME_DIR/spnav.sock then /var/run/spnav.sock.
    void connectToDaemon(const QString &path = {});
    void disconnectFromDaemon();
    bool isConnected() const { return m_ready; }
    int protocolVersion() const { return m_proto; }

    /// Send a request. \a cb runs once with the response (ok=false on disconnect/timeout).
    void request(quint32 req, const std::array<qint32, 7> &data, QObject *context, Callback cb);
    /// String-returning request (device name/path, serial dev, socket path).
    void requestString(quint32 req, QObject *context, StringCallback cb);

    void setRequestTimeout(int ms) { m_timeoutMs = ms; }
    /// Also receive the device's raw axis values (one axis per event, before sensitivity, dead zone and inversion),
    /// which keep flowing when spacenavd's sensitivity is zero. Off by default; remembered across reconnects.
    void setRawAxisEnabled(bool on);
    bool rawAxisEnabled() const { return m_rawAxis; }

Q_SIGNALS:
    void connected();
    void disconnected();
    void motion(int x, int y, int z, int rx, int ry, int rz, int period);
    void button(int bnum, bool pressed);
    /// Physical button state, sent even when spacenavd consumes the press for an action or key.
    void rawButton(int bnum, bool pressed);
    /// One axis of the device (index as the device reports it) with its raw value, about +-350 at full deflection.
    void rawAxis(int idx, int value);
    void deviceChanged(int op, int devType, int vendorId, int productId); // op: 0 add, 1 remove
    void configChanged(int cfg);

private:
    struct Pending {
        quint32 req;
        QPointer<QObject> context;
        bool hasContext;
        Callback cb;
        StringCallback scb;
        QByteArray str;
        int expect = -1;
        QElapsedTimer age;
    };
    void onReadyRead();
    void onSocketError();
    void handleHandshake();
    void handlePacket(const Spnav::Packet &p);
    void failAllPending();
    void finish(Pending &p, const SpnavResponse &r);
    void sendPacket(quint32 req, const std::array<qint32, 7> &data);
    void sendEventMask();

    QLocalSocket m_sock;
    QByteArray m_buf;
    QTimer m_handshakeTimer;
    QTimer m_timeoutTimer;
    std::deque<Pending> m_pending;
    bool m_ready = false;
    bool m_handshaking = false;
    bool m_rawAxis = false;
    int m_proto = 0;
    int m_timeoutMs = 2000;
};
