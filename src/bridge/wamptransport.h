// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QByteArray>
#include <QObject>

/// One text message at a time, in and out. Implemented by the WebSocket connection in production and by a fake in tests.
class WampTransport : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    virtual void send(const QByteArray &json) = 0;
    virtual void close() = 0;

Q_SIGNALS:
    void received(const QByteArray &json);
    void closed();
};
