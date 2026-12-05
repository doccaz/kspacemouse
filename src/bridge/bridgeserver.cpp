// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "bridgeserver.h"

#include "bridgecontroller.h"
#include "websockettransport.h"
#include "wampsession.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QTimer>
#include <QWebSocketCorsAuthenticator>

namespace {
const int kMaxRequestBytes = 16 * 1024;
const qint64 kMaxMessageBytes = 1024 * 1024;

QString statusText(int code)
{
    switch (code) {
    case 200: return QStringLiteral("OK");
    case 204: return QStringLiteral("No Content");
    case 400: return QStringLiteral("Bad Request");
    case 404: return QStringLiteral("Not Found");
    case 405: return QStringLiteral("Method Not Allowed");
    case 431: return QStringLiteral("Request Header Fields Too Large");
    case 503: return QStringLiteral("Service Unavailable");
    }
    return QStringLiteral("Error");
}

bool isHeaderToken(const QString &s)
{
    for (QChar c : s)
        if (!(c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char(',') || c == QLatin1Char(' '))) return false;
    return true;
}
} // namespace

/// One page connected over WebSocket: the socket, the WAMP session on it, and the controller driving the page's camera.
class BridgeServer::Connection : public QObject
{
public:
    Connection(QWebSocket *ws, const BridgeServerConfig &cfg, BridgeServer *server) : QObject(server), socket(ws)
    {
        socket->setParent(this);
        socket->setMaxAllowedIncomingMessageSize(kMaxMessageBytes);
        socket->setMaxAllowedIncomingFrameSize(kMaxMessageBytes);
        transport = new WebSocketTransport(socket, this);
        session = new WampSession(transport, this);
        controller = new BridgeController(session, this);
        controller->setAllowedClients(cfg.allowedClients);
        controller->setFeel(cfg.feel);
        controller->setResponse(cfg.response);
        controller->setButtonBindings(cfg.buttons);
        connect(controller, &BridgeController::commandsChanged, server, [server, this] {
            Q_EMIT server->commandsChanged(controller->clientName(), controller->commandTree().toJson());
        });
        connect(controller, &BridgeController::clientRefused, server, &BridgeServer::clientRefused);
        connect(controller, &BridgeController::frameFinished, server, &BridgeServer::frameFinished);
        connect(controller, &BridgeController::stateChanged, server, &BridgeServer::clientsChanged);
        connect(session, &WampSession::closed, server, [server, this] { server->remove(this); });
        session->begin(QStringLiteral("kspacemouse-bridge"));
    }
    QWebSocket *socket;
    WebSocketTransport *transport;
    WampSession *session;
    BridgeController *controller;
};

/// A TLS connection that has not said what it wants yet. Waits for the whole request head, then answers it as plain HTTP
/// or hands the socket on to the WebSocket server.
class BridgeServer::Pending : public QObject
{
public:
    Pending(QSslSocket *s, BridgeServer *server) : QObject(&server->m_pendingHolder), m_socket(s), m_server(server)
    {
        s->setParent(this);
        connect(s, &QSslSocket::readyRead, this, &Pending::onReadyRead);
        connect(s, &QSslSocket::disconnected, this, &QObject::deleteLater);
        auto *timer = new QTimer(this);
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, this, [this] { m_socket->abort(); });
        timer->start(server->m_config.requestTimeoutMs);
        if (s->bytesAvailable() > 0) QMetaObject::invokeMethod(this, &Pending::onReadyRead, Qt::QueuedConnection);
    }

private:
    struct Request {
        QString method, path;
        QMap<QString, QString> headers; // lower-cased names
    };

    void respond(int status, const QByteArray &contentType, const QByteArray &body, const QByteArray &extraHeaders = {})
    {
        QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + " " + statusText(status).toLatin1() + "\r\n";
        if (!contentType.isEmpty()) out += "Content-Type: " + contentType + "\r\n";
        out += "Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n";
        out += extraHeaders + "\r\n" + body;
        m_socket->write(out);
        m_socket->disconnectFromHost();
        m_done = true;
    }

    QByteArray corsHeaders(const Request &r, bool preflight) const
    {
        const QString origin = r.headers.value(QStringLiteral("origin"));
        if (origin.isEmpty() || !m_server->originAllowed(origin)) return {};
        QByteArray h = "Access-Control-Allow-Origin: " + origin.toLatin1() + "\r\nVary: Origin\r\n";
        if (preflight) {
            h += "Access-Control-Allow-Methods: GET, OPTIONS\r\nAccess-Control-Max-Age: 600\r\n";
            const QString asked = r.headers.value(QStringLiteral("access-control-request-headers"));
            if (!asked.isEmpty() && isHeaderToken(asked)) h += "Access-Control-Allow-Headers: " + asked.toLatin1() + "\r\n";
            // Chrome asks permission before a public page may reach a loopback address
            if (r.headers.value(QStringLiteral("access-control-request-private-network")).compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0)
                h += "Access-Control-Allow-Private-Network: true\r\n";
        }
        return h;
    }

    void onReadyRead()
    {
        if (m_done) return;
        const QByteArray head = m_socket->peek(kMaxRequestBytes + 1);
        const int end = head.indexOf("\r\n\r\n");
        if (end < 0) {
            if (head.size() > kMaxRequestBytes) respond(431, "text/plain", "Request header too large\n");
            return;
        }
        Request r;
        const QList<QByteArray> lines = head.left(end).split('\n');
        const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
        if (first.size() != 3 || !first.at(2).startsWith("HTTP/1.")) return respond(400, "text/plain", "Bad request\n");
        r.method = QString::fromLatin1(first.at(0));
        r.path = QString::fromLatin1(first.at(1));
        for (int i = 1; i < lines.size(); ++i) {
            const QByteArray l = lines.at(i).trimmed();
            const int c = l.indexOf(':');
            if (c > 0) r.headers.insert(QString::fromLatin1(l.left(c)).trimmed().toLower(), QString::fromLatin1(l.mid(c + 1)).trimmed());
        }

        const bool upgrade = r.headers.value(QStringLiteral("upgrade")).compare(QStringLiteral("websocket"), Qt::CaseInsensitive) == 0;
        if (upgrade) {
            if (r.path != QStringLiteral("/")) return respond(404, "text/plain", "Not found\n");
            if (m_server->m_connections.size() >= m_server->m_config.maxConnections) return respond(503, "text/plain", "Too many connections\n");
            m_done = true;
            QSslSocket *s = m_socket;
            s->disconnect(this);
            s->setParent(nullptr);
            m_socket = nullptr;
            m_server->m_ws.handleConnection(s); // the request is still in the socket's buffer
            deleteLater();
            return;
        }

        m_socket->readAll(); // the head is consumed; a body, if any, is ignored
        const QString path = r.path.section(QLatin1Char('?'), 0, 0);
        const bool known = path == QStringLiteral("/") || path == QStringLiteral("/3dconnexion/nlproxy");
        if (r.method != QStringLiteral("GET") && r.method != QStringLiteral("OPTIONS")) return respond(405, "text/plain", "Method not allowed\n", "Allow: GET, OPTIONS\r\n");
        if (!known) return respond(404, "text/plain", "Not found\n");
        if (r.method == QStringLiteral("OPTIONS")) return respond(204, {}, {}, corsHeaders(r, true));
        if (path == QStringLiteral("/")) {
            return respond(200, "text/html; charset=utf-8",
                           "<!doctype html><meta charset=utf-8><title>KSpaceMouse bridge</title>"
                           "<h1>KSpaceMouse bridge</h1><p>The bridge is running. Your browser now trusts this address; "
                           "you can close this tab and go back to your CAD application.</p>\n");
        }
        const QJsonObject info{{QStringLiteral("port"), int(m_server->port())}, {QStringLiteral("version"), m_server->m_config.version}};
        respond(200, "application/json", QJsonDocument(info).toJson(QJsonDocument::Compact), corsHeaders(r, false));
    }

    QSslSocket *m_socket;
    BridgeServer *m_server;
    bool m_done = false;
};

BridgeServer::BridgeServer(const BridgeServerConfig &config, QObject *parent)
    : QObject(parent), m_config(config), m_https(this), m_ws(QStringLiteral("kspacemouse-bridge"), QWebSocketServer::NonSecureMode, this)
{
    m_ws.setSupportedSubprotocols({QStringLiteral("wamp")});
    connect(&m_ws, &QWebSocketServer::newConnection, this, &BridgeServer::onNewWebSocket);
    connect(&m_ws, &QWebSocketServer::originAuthenticationRequired, this, [this](QWebSocketCorsAuthenticator *a) {
        a->setAllowed(a->origin().isEmpty() || originAllowed(a->origin())); // browsers always send one; tools may not
    });
    connect(&m_https, &QSslServer::pendingConnectionAvailable, this, &BridgeServer::onNewTlsConnection);
}

BridgeServer::~BridgeServer()
{
    stop();
}

bool BridgeServer::originAllowed(const QString &origin) const
{
    return m_config.allowedOrigins.contains(origin);
}

bool BridgeServer::start(QString *error)
{
    if (listening()) return true;
    auto fail = [&](const QString &why) {
        if (error) *error = why;
        return false;
    };
    if (m_config.certificate.isNull() || m_config.key.isNull()) return fail(tr("The bridge has no certificate"));
    QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
    ssl.setLocalCertificate(m_config.certificate);
    ssl.setPrivateKey(m_config.key);
    ssl.setProtocol(QSsl::TlsV1_2OrLater);
    ssl.setPeerVerifyMode(QSslSocket::VerifyNone);
    m_https.setSslConfiguration(ssl);
    m_https.setHandshakeTimeout(m_config.requestTimeoutMs);
    if (!m_https.listen(m_config.address, m_config.port))
        return fail(tr("Cannot listen on %1:%2: %3").arg(m_config.address.toString()).arg(m_config.port).arg(m_https.errorString()));
    return true;
}

void BridgeServer::stop()
{
    m_https.close();
    const auto all = m_connections;
    for (Connection *c : all) c->socket->close();
    qDeleteAll(m_connections);
    m_connections.clear();
    const auto pending = m_pendingHolder.children();
    qDeleteAll(pending);
    Q_EMIT clientsChanged();
}

int BridgeServer::clientCount() const
{
    return int(m_connections.size());
}

int BridgeServer::activeClientCount() const
{
    int n = 0;
    for (const Connection *c : m_connections) n += c->controller->active();
    return n;
}

void BridgeServer::onNewTlsConnection()
{
    while (QTcpSocket *s = m_https.nextPendingConnection()) {
        auto *ssl = qobject_cast<QSslSocket *>(s);
        if (!ssl) {
            s->deleteLater();
            continue;
        }
        new Pending(ssl, this);
    }
}

void BridgeServer::onNewWebSocket()
{
    while (QWebSocket *ws = m_ws.nextPendingConnection()) {
        if (m_connections.size() >= m_config.maxConnections) {
            ws->close(QWebSocketProtocol::CloseCodePolicyViolated);
            ws->deleteLater();
            continue;
        }
        auto *c = new Connection(ws, m_config, this);
        m_connections.append(c);
        Q_EMIT clientsChanged();
    }
}

void BridgeServer::remove(Connection *c)
{
    if (!m_connections.removeOne(c)) return;
    c->deleteLater();
    Q_EMIT clientsChanged();
}

void BridgeServer::setAllowedOrigins(const QStringList &origins)
{
    m_config.allowedOrigins = origins;
    const auto all = m_connections;
    for (Connection *c : all)
        if (!originAllowed(c->socket->origin())) c->socket->close(QWebSocketProtocol::CloseCodePolicyViolated);
}

void BridgeServer::setAllowedClients(const QStringList &names)
{
    m_config.allowedClients = names;
    for (Connection *c : std::as_const(m_connections)) c->controller->setAllowedClients(names);
    Q_EMIT clientsChanged();
}

void BridgeServer::setResponse(const ViewMath::InputResponse &response)
{
    m_config.response = response;
    for (Connection *c : std::as_const(m_connections)) c->controller->setResponse(response);
}

void BridgeServer::setFeel(const ViewMath::Feel &feel)
{
    m_config.feel = feel;
    for (Connection *c : std::as_const(m_connections)) c->controller->setFeel(feel);
}

void BridgeServer::setButtonBindings(const ButtonBindings &bindings)
{
    m_config.buttons = bindings;
    for (Connection *c : std::as_const(m_connections)) c->controller->setButtonBindings(bindings);
}

QJsonObject BridgeServer::commandTrees() const
{
    QJsonObject out;
    for (const Connection *c : m_connections)
        if (!c->controller->clientName().isEmpty() && !c->controller->commandTree().isEmpty()) out.insert(c->controller->clientName(), c->controller->commandTree().toJson());
    return out;
}

QStringList BridgeServer::clientNames() const
{
    QStringList names;
    for (const Connection *c : m_connections)
        if (!c->controller->clientName().isEmpty()) names << c->controller->clientName();
    return names;
}

void BridgeServer::motion(const ViewMath::Motion &m)
{
    for (Connection *c : std::as_const(m_connections)) c->controller->motion(m);
}

void BridgeServer::button(int id, bool pressed)
{
    for (Connection *c : std::as_const(m_connections)) c->controller->button(id, pressed);
}
