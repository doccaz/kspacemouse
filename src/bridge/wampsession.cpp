// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "wampsession.h"

#include <QLoggingCategory>
#include <QRandomGenerator>

Q_LOGGING_CATEGORY(wampLog, "kspacemouse.bridge.wamp")

WampSession::WampSession(WampTransport *transport, QObject *parent) : QObject(parent), m_transport(transport)
{
    connect(transport, &WampTransport::received, this, &WampSession::onReceived);
    connect(transport, &WampTransport::closed, this, [this] {
        if (m_closed) return;
        m_closed = true;
        completeAll(QStringLiteral("closed"), tr("The browser closed the connection"));
        Q_EMIT closed();
    });
}

QString WampSession::randomId(int length)
{
    static const QString alphabet = QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789");
    QString id;
    for (int i = 0; i < length; ++i) id.append(alphabet.at(int(QRandomGenerator::global()->bounded(quint32(alphabet.size())))));
    return id;
}

void WampSession::begin(const QString &serverIdent)
{
    m_sessionId = randomId(16);
    sendOut(Wamp::serialize(Wamp::welcome(m_sessionId, 1, serverIdent)));
}

QString WampSession::resolve(const QString &curie) const
{
    const int colon = curie.indexOf(QLatin1Char(':'));
    if (colon < 0) return curie;
    const auto it = m_prefixes.constFind(curie.left(colon));
    return it == m_prefixes.constEnd() ? curie : it.value() + curie.mid(colon + 1);
}

void WampSession::sendOut(const QByteArray &json)
{
    qCDebug(wampLog, "-> %s", json.left(400).constData());
    m_transport->send(json);
}

void WampSession::onReceived(const QByteArray &json)
{
    qCDebug(wampLog, "<- %s", json.left(400).constData());
    const auto msg = Wamp::parse(json);
    if (!msg) {
        Q_EMIT protocolError(tr("Not a WAMP message: %1").arg(QString::fromUtf8(json.left(120))));
        return;
    }
    using T = Wamp::MessageType;
    switch (msg->type) {
    case T::Prefix:
        m_prefixes.insert(msg->fields.at(0).toString(), msg->fields.at(1).toString());
        break;
    case T::Call: {
        const QString id = Wamp::callId(*msg), proc = Wamp::procUri(*msg);
        const auto it = m_calls.constFind(resolve(proc));
        if (it == m_calls.constEnd()) {
            sendOut(Wamp::serialize(Wamp::callError(id, QStringLiteral("wamp.error.not_found"), tr("RPC %1 is not registered").arg(proc))));
            break;
        }
        const CallOutcome out = it.value()(Wamp::callArgs(*msg));
        sendOut(Wamp::serialize(out.ok ? Wamp::callResult(id, out.value) : Wamp::callError(id, out.errorUri, out.description)));
        break;
    }
    case T::Subscribe: {
        const QString topic = resolve(msg->fields.at(0).toString());
        const auto it = m_subscribes.constFind(topic);
        if (it != m_subscribes.constEnd()) it.value()(topic);
        break;
    }
    case T::CallResult:
    case T::CallError: {
        const QString id = msg->fields.at(0).toString();
        auto it = m_inFlight.find(id);
        if (it == m_inFlight.end()) break; // an answer to nothing we asked, or one that already timed out
        Pending p = it.value();
        m_inFlight.erase(it);
        if (p.timer) { p.timer->stop(); p.timer->deleteLater(); }
        RpcResult r;
        if (msg->type == T::CallResult) {
            r.ok = true;
            r.value = msg->fields.at(1);
        } else {
            r.errorUri = msg->fields.at(1).toString();
            r.description = msg->fields.at(2).toString();
        }
        p.done(r);
        break;
    }
    case T::Welcome:
    case T::Unsubscribe:
    case T::Publish:
    case T::Event:
        break; // nothing a browser sends us needs an answer
    }
}

void WampSession::rpc(const QString &topic, const QString &method, const QJsonArray &args, std::function<void(const RpcResult &)> done)
{
    if (m_closed) {
        QTimer::singleShot(0, this, [done = std::move(done)] { done({false, {}, QStringLiteral("closed"), QStringLiteral("connection closed")}); });
        return;
    }
    const QString id = randomId(18);
    QJsonArray inner{2, id, method, QString()};
    for (const QJsonValue &v : args) inner.append(v);
    Pending p;
    p.done = std::move(done);
    p.timer = new QTimer(this);
    p.timer->setSingleShot(true);
    connect(p.timer, &QTimer::timeout, this, [this, id] {
        auto it = m_inFlight.find(id);
        if (it == m_inFlight.end()) return;
        Pending timedOut = it.value();
        m_inFlight.erase(it);
        timedOut.timer->deleteLater();
        timedOut.done({false, {}, QStringLiteral("timeout"), tr("The browser did not answer")});
    });
    p.timer->start(m_timeoutMs);
    m_inFlight.insert(id, p);
    sendOut(Wamp::serialize(Wamp::event(topic, inner)));
}

void WampSession::post(const QString &topic, const QString &method, const QJsonArray &args)
{
    if (m_closed) return;
    QJsonArray inner{2, randomId(18), method, QString()};
    for (const QJsonValue &v : args) inner.append(v);
    sendOut(Wamp::serialize(Wamp::event(topic, inner)));
}

void WampSession::completeAll(const QString &uri, const QString &desc)
{
    const auto pending = m_inFlight;
    m_inFlight.clear();
    for (auto it = pending.cbegin(); it != pending.cend(); ++it) {
        if (it.value().timer) { it.value().timer->stop(); it.value().timer->deleteLater(); }
        it.value().done({false, {}, uri, desc});
    }
}
