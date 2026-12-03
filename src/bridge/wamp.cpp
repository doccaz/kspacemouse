// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "wamp.h"

#include <QJsonDocument>

namespace Wamp {

// Minimum number of fields (after the type) each message must carry.
static int minFields(MessageType t)
{
    switch (t) {
    case MessageType::Welcome: return 3;   // session id, version, server ident
    case MessageType::Prefix: return 2;    // prefix, uri
    case MessageType::Call: return 2;      // call id, procedure
    case MessageType::CallResult: return 2; // call id, result
    case MessageType::CallError: return 3; // call id, error uri, description
    case MessageType::Subscribe: return 1;
    case MessageType::Unsubscribe: return 1;
    case MessageType::Publish: return 2;
    case MessageType::Event: return 2;     // topic, payload
    }
    return 0;
}

std::optional<Message> parse(const QByteArray &json)
{
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isArray()) return std::nullopt;
    QJsonArray a = doc.array();
    if (a.isEmpty() || !a.at(0).isDouble()) return std::nullopt;
    const int t = a.at(0).toInt(-1);
    if (t < int(MessageType::Welcome) || t > int(MessageType::Event)) return std::nullopt;
    Message m{MessageType(t), {}};
    for (int i = 1; i < a.size(); ++i) m.fields.append(a.at(i));
    if (m.fields.size() < minFields(m.type)) return std::nullopt;

    // The string-valued slots must really be strings, or later code would act on garbage.
    auto stringAt = [&](int i) { return m.fields.at(i).isString(); };
    switch (m.type) {
    case MessageType::Prefix:
        if (!stringAt(0) || !stringAt(1)) return std::nullopt;
        break;
    case MessageType::Call:
    case MessageType::CallResult:
        if (!stringAt(0) || (m.type == MessageType::Call && !stringAt(1))) return std::nullopt;
        break;
    case MessageType::CallError:
        if (!stringAt(0) || !stringAt(1) || !stringAt(2)) return std::nullopt;
        break;
    case MessageType::Subscribe:
    case MessageType::Unsubscribe:
    case MessageType::Publish:
    case MessageType::Event:
        if (!stringAt(0)) return std::nullopt;
        break;
    case MessageType::Welcome:
        break;
    }
    return m;
}

QByteArray serialize(const Message &m)
{
    QJsonArray a{int(m.type)};
    for (const QJsonValue &v : m.fields) a.append(v);
    return QJsonDocument(a).toJson(QJsonDocument::Compact);
}

Message welcome(const QString &sessionId, int version, const QString &serverIdent)
{
    return {MessageType::Welcome, QJsonArray{sessionId, version, serverIdent}};
}
Message callResult(const QString &callId, const QJsonValue &result) { return {MessageType::CallResult, QJsonArray{callId, result}}; }
Message callError(const QString &callId, const QString &errorUri, const QString &description)
{
    return {MessageType::CallError, QJsonArray{callId, errorUri, description}};
}
Message call(const QString &callId, const QString &procUri, const QJsonArray &args)
{
    QJsonArray f{callId, procUri};
    for (const QJsonValue &v : args) f.append(v);
    return {MessageType::Call, f};
}
Message event(const QString &topic, const QJsonValue &payload) { return {MessageType::Event, QJsonArray{topic, payload}}; }

QString callId(const Message &m) { return m.fields.at(0).toString(); }
QString procUri(const Message &m) { return m.fields.at(1).toString(); }
QJsonArray callArgs(const Message &m)
{
    QJsonArray args;
    for (int i = 2; i < m.fields.size(); ++i) args.append(m.fields.at(i));
    return args;
}

} // namespace Wamp
