// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QJsonArray>
#include <QJsonValue>
#include <QString>
#include <optional>

/// WAMP v1 messages, as 3Dconnexion's browser clients use them: a JSON array whose first element is the type.
namespace Wamp {

enum class MessageType { Welcome = 0, Prefix = 1, Call = 2, CallResult = 3, CallError = 4, Subscribe = 5, Unsubscribe = 6, Publish = 7, Event = 8 };

struct Message {
    MessageType type;
    QJsonArray fields; ///< everything after the type
};

/// nullopt for anything that is not a well-formed message (not JSON, not an array, unknown type, too few fields).
std::optional<Message> parse(const QByteArray &json);
QByteArray serialize(const Message &m);

Message welcome(const QString &sessionId, int version, const QString &serverIdent);
Message callResult(const QString &callId, const QJsonValue &result);
Message callError(const QString &callId, const QString &errorUri, const QString &description);
Message call(const QString &callId, const QString &procUri, const QJsonArray &args);
Message event(const QString &topic, const QJsonValue &payload);

// Accessors for Call messages
QString callId(const Message &m);
QString procUri(const Message &m);
QJsonArray callArgs(const Message &m);

} // namespace Wamp
