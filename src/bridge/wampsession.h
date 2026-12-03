// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "wamp.h"
#include "wamptransport.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonValue>
#include <QObject>
#include <QTimer>
#include <functional>

/// What a handler answers to a browser's call.
struct CallOutcome {
    bool ok = true;
    QJsonValue value;
    QString errorUri, description;
    static CallOutcome success(const QJsonValue &v) { return {true, v, {}, {}}; }
    static CallOutcome failure(const QString &uri, const QString &desc) { return {false, {}, uri, desc}; }
};

/// What came back when the server called the browser.
struct RpcResult {
    bool ok = false;
    QJsonValue value;
    QString errorUri, description; ///< "timeout" or "closed" when the browser never answered
};

/// One browser connection speaking WAMP v1. The browser calls procedures here (create the mouse, create the
/// controller, report focus) and subscribes to topics; for the other direction the server wraps its calls in
/// Events on the controller's topic and the browser answers with CallResult/CallError, which is how the 3Dconnexion
/// proxy works.
class WampSession : public QObject
{
    Q_OBJECT
public:
    using CallHandler = std::function<CallOutcome(const QJsonArray &args)>;
    using SubscribeHandler = std::function<void(const QString &resolvedTopic)>;

    explicit WampSession(WampTransport *transport, QObject *parent = nullptr);

    /// Send the Welcome (protocol version 1) that starts a session.
    void begin(const QString &serverIdent);

    /// Expand a "prefix:rest" name with the prefixes the browser declared; names that cannot be expanded come back unchanged.
    QString resolve(const QString &curie) const;

    /// Handlers are registered under the fully resolved URI.
    void onCall(const QString &resolvedUri, CallHandler handler) { m_calls.insert(resolvedUri, std::move(handler)); }
    void onSubscribe(const QString &resolvedTopic, SubscribeHandler handler) { m_subscribes.insert(resolvedTopic, std::move(handler)); }

    /// Call \a method in the browser (\a args follow the empty second slot the real proxy sends); \a done runs exactly once.
    void rpc(const QString &topic, const QString &method, const QJsonArray &args, std::function<void(const RpcResult &)> done);
    /// Like rpc() but without waiting for an answer: for updates the page applies and may never acknowledge
    /// (DRIFT//LOCK does not). Any answer that does arrive is ignored.
    void post(const QString &topic, const QString &method, const QJsonArray &args);
    void setRpcTimeout(int ms) { m_timeoutMs = ms; }

Q_SIGNALS:
    void protocolError(const QString &what); ///< a message that could not be understood; the session carries on
    void closed();

private:
    void onReceived(const QByteArray &json);
    void sendOut(const QByteArray &json);
    void completeAll(const QString &uri, const QString &desc);
    static QString randomId(int length);

    struct Pending {
        std::function<void(const RpcResult &)> done;
        QTimer *timer = nullptr;
    };

    WampTransport *m_transport;
    QHash<QString, QString> m_prefixes;
    QHash<QString, CallHandler> m_calls;
    QHash<QString, SubscribeHandler> m_subscribes;
    QHash<QString, Pending> m_inFlight;
    QString m_sessionId;
    int m_timeoutMs = 3000;
    bool m_closed = false;
};
