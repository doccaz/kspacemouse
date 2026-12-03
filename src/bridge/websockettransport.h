// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "wamptransport.h"

#include <QWebSocket>

/// A WampTransport over a connected QWebSocket (which it does not own).
class WebSocketTransport : public WampTransport
{
    Q_OBJECT
public:
    explicit WebSocketTransport(QWebSocket *socket, QObject *parent = nullptr) : WampTransport(parent), m_socket(socket)
    {
        connect(socket, &QWebSocket::textMessageReceived, this, [this](const QString &text) { Q_EMIT received(text.toUtf8()); });
        connect(socket, &QWebSocket::disconnected, this, [this] { Q_EMIT closed(); });
    }
    void send(const QByteArray &json) override
    {
        if (m_socket->state() == QAbstractSocket::ConnectedState) m_socket->sendTextMessage(QString::fromUtf8(json));
    }
    void close() override { m_socket->close(); }

private:
    QWebSocket *m_socket;
};
