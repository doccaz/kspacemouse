// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Shared by the bridge tests: a plain HTTPS client and a scripted browser speaking the 3Dconnexion WAMP conversation.
#pragma once
#include "viewmath.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QSslSocket>
#include <QTest>
#include <QWebSocket>
#include <QWebSocketHandshakeOptions>

using namespace ViewMath;

struct Response {
    int status = 0;
    QMap<QString, QString> headers; // lower-cased names
    QByteArray body;
    bool closedByServer = false;
};

/// Plain HTTPS client: sends raw bytes, reads until the server hangs up.
inline Response https(quint16 port, const QByteArray &request, int waitMs = 3000)
{
    // The server lives in this thread, so waiting has to keep the event loop turning.
    QSslSocket s;
    s.setPeerVerifyMode(QSslSocket::VerifyNone);
    s.connectToHostEncrypted(QStringLiteral("127.0.0.1"), port);
    Response r;
    QElapsedTimer t;
    t.start();
    while (!s.isEncrypted() && s.state() != QAbstractSocket::UnconnectedState && t.elapsed() < waitMs) QTest::qWait(5);
    if (!s.isEncrypted()) return r;
    s.write(request);
    QByteArray all;
    while (s.state() == QAbstractSocket::ConnectedState && t.elapsed() < waitMs) {
        QTest::qWait(5);
        all += s.readAll();
    }
    all += s.readAll();
    r.closedByServer = s.state() != QAbstractSocket::ConnectedState;
    const int split = all.indexOf("\r\n\r\n");
    if (split < 0) return r;
    const QList<QByteArray> lines = all.left(split).split('\n');
    r.status = lines.value(0).split(' ').value(1).toInt();
    for (int i = 1; i < lines.size(); ++i) {
        const QByteArray l = lines.at(i).trimmed();
        const int c = l.indexOf(':');
        if (c > 0) r.headers.insert(QString::fromLatin1(l.left(c)).toLower(), QString::fromLatin1(l.mid(c + 1)).trimmed());
    }
    r.body = all.mid(split + 4);
    return r;
}

inline QByteArray get(const QString &path, const QString &origin = {}, const QString &method = QStringLiteral("GET"), const QByteArray &extra = {})
{
    QByteArray req = method.toLatin1() + " " + path.toLatin1() + " HTTP/1.1\r\nHost: 127.51.68.120:8181\r\nConnection: close\r\n";
    if (!origin.isEmpty()) req += "Origin: " + origin.toLatin1() + "\r\n";
    return req + extra + "\r\n";
}

/// A browser: connects, runs the 3Dconnexion handshake, then answers the server's reads from a table.
class Browser : public QObject
{
    Q_OBJECT
public:
    QWebSocket ws;
    QHash<QString, QJsonValue> props;
    QList<std::pair<QString, QJsonValue>> writes;
    QStringList received;
    QString name = QStringLiteral("DRIFT//LOCK");
    bool handshake = true;
    int reads = 0;
    bool ackWrites = true; ///< DRIFT//LOCK does not answer view updates
    QJsonObject commands;  ///< sent right after the handshake as the page's command list, when not empty

    explicit Browser(const QString &origin) : ws(origin)
    {
        connect(&ws, &QWebSocket::sslErrors, this, [this] { ws.ignoreSslErrors(); });
        connect(&ws, &QWebSocket::textMessageReceived, this, &Browser::onMessage);
        connect(&ws, &QWebSocket::connected, this, [this] { if (handshake) start(); });
        props = {{QStringLiteral("view.perspective"), true},
                 {QStringLiteral("view.affine"), matToJson(identity())},
                 {QStringLiteral("model.extents"), extentsToJson({-1, -1, -1, 1, 1, 1})},
                 {QStringLiteral("views.front"), matToJson(identity())}};
    }
    void open(quint16 port, bool wamp = true, const QString &host = QStringLiteral("127.0.0.1"))
    {
        QWebSocketHandshakeOptions o;
        if (wamp) o.setSubprotocols({QStringLiteral("wamp")});
        ws.open(QNetworkRequest(QUrl(QStringLiteral("wss://%1:%2/").arg(host).arg(port))), o);
    }
    void send(const QJsonArray &a) { ws.sendTextMessage(QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact))); }
    QJsonValue lastWrite(const QString &p) const
    {
        for (int i = writes.size() - 1; i >= 0; --i) if (writes.at(i).first == p) return writes.at(i).second;
        return QJsonValue::Undefined;
    }

private:
    const QString topic = QStringLiteral("3dconnexion:3dcontroller/controller0");
    void start()
    {
        send({1, QStringLiteral("3dx_rpc"), QStringLiteral("wss://127.51.68.120/3dconnexion#")});
        send({1, QStringLiteral("3dconnexion"), QStringLiteral("wss://127.51.68.120/3dconnexion")});
        send({1, QStringLiteral("self"), QStringLiteral("https://driftlock.online/")});
        send({2, QStringLiteral("m"), QStringLiteral("3dx_rpc:create"), QStringLiteral("3dconnexion:3dmouse"), QStringLiteral("0.3.11")});
        send({2, QStringLiteral("c"), QStringLiteral("3dx_rpc:create"), QStringLiteral("3dconnexion:3dcontroller"), QStringLiteral("mouse0"),
              QJsonObject{{QStringLiteral("version"), 0}, {QStringLiteral("name"), name}}});
        send({5, topic});
        send({2, QStringLiteral("f"), QStringLiteral("3dx_rpc:update"), topic, QJsonObject{{QStringLiteral("focus"), true}}});
        if (!commands.isEmpty()) send({2, QStringLiteral("k"), QStringLiteral("3dx_rpc:update"), topic, QJsonObject{{QStringLiteral("commands"), commands}}});
    }
    void onMessage(const QString &text)
    {
        received << text;
        const QJsonArray m = QJsonDocument::fromJson(text.toUtf8()).array();
        if (m.at(0).toInt() != 8 || !m.at(2).isArray()) return;
        const QJsonArray c = m.at(2).toArray();
        const QString id = c.at(1).toString(), method = c.at(2).toString(), prop = c.at(4).toString();
        if (method == QStringLiteral("self:read")) {
            ++reads;
            if (props.contains(prop)) send({3, id, props.value(prop)});
            else send({4, id, QStringLiteral("self:read#generic"), QString(prop + QStringLiteral(" unknown property"))});
        } else {
            writes.append({prop, c.at(5)});
            if (prop == QStringLiteral("view.affine")) props[prop] = c.at(5);
            if (ackWrites) send({3, id, QJsonValue::Null});
        }
    }
};


/// An Onshape-shaped command list: Sketch (Line) and Part Studio (Extrude, Fillet), ids prefixed with their category.
inline QJsonObject sampleCommands(const QString &activeSet = QStringLiteral("Part Studio"))
{
    auto cmd = [](const QString &cat, const QString &id, const QString &label) {
        return QJsonObject{{QStringLiteral("id"), QString(cat + QLatin1Char('-') + id)}, {QStringLiteral("label"), label}, {QStringLiteral("type"), 2}};
    };
    auto cat = [](const QString &name, const QJsonArray &cmds) {
        return QJsonObject{{QStringLiteral("id"), name}, {QStringLiteral("label"), name}, {QStringLiteral("type"), 0},
                           {QStringLiteral("nodes"), QJsonArray{QJsonObject{{QStringLiteral("id"), QString(QStringLiteral("Action_Id_") + name)}, {QStringLiteral("label"), QStringLiteral("Commands")}, {QStringLiteral("type"), 1}, {QStringLiteral("nodes"), cmds}}}}};
    };
    return QJsonObject{{QStringLiteral("activeSet"), activeSet},
                       {QStringLiteral("tree"), QJsonObject{{QStringLiteral("nodes"), QJsonArray{
                            cat(QStringLiteral("Sketch"), {cmd(QStringLiteral("Sketch"), QStringLiteral("LINESEGMENT"), QStringLiteral("Line"))}),
                            cat(QStringLiteral("Part Studio"), {cmd(QStringLiteral("Part Studio"), QStringLiteral("extrude"), QStringLiteral("Extrude")), cmd(QStringLiteral("Part Studio"), QStringLiteral("fillet"), QStringLiteral("Fillet"))})}}}}};
}

/// Like sampleCommands(), with the commands Onshape's suggested buttons point at (Sketch, Dimension, Insert).
inline QJsonObject sampleOnshapeCommands(const QString &activeSet = QStringLiteral("Part Studio"))
{
    auto cmd = [](const QString &cat, const QString &id, const QString &label) {
        return QJsonObject{{QStringLiteral("id"), QString(cat + QLatin1Char('-') + id)}, {QStringLiteral("label"), label}, {QStringLiteral("type"), 2}};
    };
    auto cat = [](const QString &name, const QJsonArray &cmds) {
        return QJsonObject{{QStringLiteral("id"), name}, {QStringLiteral("label"), name}, {QStringLiteral("type"), 0},
                           {QStringLiteral("nodes"), QJsonArray{QJsonObject{{QStringLiteral("id"), QString(QStringLiteral("Action_Id_") + name)}, {QStringLiteral("label"), QStringLiteral("Commands")}, {QStringLiteral("type"), 1}, {QStringLiteral("nodes"), cmds}}}}};
    };
    return QJsonObject{{QStringLiteral("activeSet"), activeSet},
                       {QStringLiteral("tree"), QJsonObject{{QStringLiteral("nodes"), QJsonArray{
                            cat(QStringLiteral("Sketch"), {cmd(QStringLiteral("Sketch"), QStringLiteral("LINESEGMENT"), QStringLiteral("Line")), cmd(QStringLiteral("Sketch"), QStringLiteral("DIMENSION"), QStringLiteral("Dimension"))}),
                            cat(QStringLiteral("Part Studio"), {cmd(QStringLiteral("Part Studio"), QStringLiteral("newSketch"), QStringLiteral("Sketch")), cmd(QStringLiteral("Part Studio"), QStringLiteral("extrude"), QStringLiteral("Extrude"))}),
                            cat(QStringLiteral("Assembly"), {cmd(QStringLiteral("Assembly"), QStringLiteral("insertPartOrAssembly"), QStringLiteral("Insert"))})}}}}};
}
