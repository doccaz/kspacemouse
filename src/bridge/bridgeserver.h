// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "commandtree.h"
#include "viewmath.h"

#include <QHostAddress>
#include <QJsonObject>
#include <QObject>
#include <QSslCertificate>
#include <QSslKey>
#include <QSslServer>
#include <QStringList>
#include <QWebSocketServer>

struct BridgeServerConfig {
    QHostAddress address = QHostAddress(QStringLiteral("127.51.68.120"));
    quint16 port = 8181;
    QSslCertificate certificate;
    QSslKey key;
    /// Websites whose pages may talk to the bridge (exact match on the Origin header).
    QStringList allowedOrigins = {QStringLiteral("https://127.51.68.120"), QStringLiteral("https://127.51.68.120:8181"), QStringLiteral("https://3dconnexion.com"),
                                  QStringLiteral("https://cad.onshape.com"), QStringLiteral("https://driftlock.online")};
    /// Names web apps announce that we will drive (see BridgeController).
    QStringList allowedClients = {QStringLiteral("Onshape"), QStringLiteral("WebThreeJS Sample"), QStringLiteral("DRIFT//LOCK")};
    ViewMath::Feel feel; ///< the user's speed adjustments
    ViewMath::InputResponse response; ///< dead zone and curve applied to the puck
    ButtonBindings buttons; ///< which of the page's commands each button runs
    int maxConnections = 8;
    int requestTimeoutMs = 5000;
    QString version = QStringLiteral("1.4.8.21486"); ///< what the info endpoint reports; clients only read it
};

/// Local HTTPS server for browser-based CAD: the info endpoint 3Dconnexion clients fetch, and the WebSocket they then open,
/// speaking WAMP. One BridgeController per connected page; motion and buttons are fanned out to all of them.
class BridgeServer : public QObject
{
    Q_OBJECT
public:
    explicit BridgeServer(const BridgeServerConfig &config, QObject *parent = nullptr);
    ~BridgeServer() override;

    bool start(QString *error = nullptr);
    void stop();
    bool listening() const { return m_https.isListening(); }
    quint16 port() const { return m_https.serverPort(); }

    int clientCount() const;       ///< connected pages
    int activeClientCount() const; ///< of those, the ones being driven right now

    /// Take effect at once: pages whose site is no longer allowed are disconnected, and the app names are
    /// re-checked for everyone already connected.
    void setAllowedOrigins(const QStringList &origins);
    void setAllowedClients(const QStringList &names);
    void setFeel(const ViewMath::Feel &feel);
    void setResponse(const ViewMath::InputResponse &response);
    void setButtonBindings(const ButtonBindings &bindings);
    /// The command lists of the pages connected now, by application name: {name: CommandTree::toJson()}.
    QJsonObject commandTrees() const;
    QStringList clientNames() const; ///< what the connected pages call themselves

    void motion(const ViewMath::Motion &m);
    void button(int id, bool pressed);

Q_SIGNALS:
    void clientsChanged();
    void clientRefused(const QString &name);
    void frameFinished(int ms, int events, bool ok);
    void commandsChanged(const QString &application, const QJsonObject &tree); ///< a page registered or changed its commands ///< from any page's controller, for diagnostics

private:
    class Connection;
    class Pending;
    void onNewTlsConnection();
    void onNewWebSocket();
    void remove(Connection *c);
    bool originAllowed(const QString &origin) const;

    BridgeServerConfig m_config;
    QSslServer m_https;
    QWebSocketServer m_ws;
    QList<Connection *> m_connections;
    QObject m_pendingHolder; ///< owns the connections still waiting to say what they want
    friend class Pending;
};
