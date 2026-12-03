// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// A WampTransport for tests: records what the session sends and lets the test play the browser.
#pragma once
#include "wamptransport.h"

#include <QJsonDocument>
#include <QJsonArray>

class FakeTransport : public WampTransport
{
    Q_OBJECT
public:
    QList<QByteArray> sent;
    bool open = true;

    void send(const QByteArray &data) override { sent.append(data); }
    void close() override { open = false; Q_EMIT closed(); }

    /// The browser sends a message (given as JSON text).
    void inject(const QByteArray &json) { Q_EMIT received(json); }
    void inject(const QJsonArray &a) { Q_EMIT received(QJsonDocument(a).toJson(QJsonDocument::Compact)); }

    /// The n-th message the session sent, parsed.
    QJsonArray at(int n) const { return QJsonDocument::fromJson(sent.at(n)).array(); }
    QJsonArray last() const { return at(sent.size() - 1); }
};
