// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "bridgeserver.h"
#include "daemoncore.h"

#include <QHostAddress>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <memory>

/// The daemon's web bridge: off until the user turns it on, remembered in a small settings file, restarted if the
/// port is busy, and fed by the puck. All the rules about who may connect live here; the server just applies them.
class BridgeService : public QObject
{
    Q_OBJECT
public:
    enum class State { Off, Listening, Failed };
    Q_ENUM(State)

    explicit BridgeService(DaemonCore *core, QObject *parent = nullptr);
    ~BridgeService() override;

    static QString defaultSettingsPath();
    static QString defaultCertificateDir();
    static QStringList defaultOrigins();
    static QStringList defaultClients();
    /// Only exact https origins (scheme, host, optional port) are kept: lower-cased, de-duplicated, at most 32.
    static double minFeel() { return 0.1; }
    static double maxFeel() { return 5.0; }
    /// Each speed pulled into [minFeel, maxFeel]; anything that is not a number means 1 (as designed).
    static ViewMath::Feel sanitizeFeel(const ViewMath::Feel &feel);
    static QStringList sanitizeOrigins(const QStringList &origins);
    /// Trimmed, non-empty, at most 64 characters, de-duplicated (case matters), at most 32.
    static QStringList sanitizeClients(const QStringList &names);

    void setSettingsPath(const QString &path) { m_settingsPath = path; }
    void setCertificateDir(const QString &dir) { m_certDir = dir; }
    void setListenAddress(const QHostAddress &address, quint16 port) { m_address = address; m_port = port; }
    void setRetryInterval(int ms) { m_retry.setInterval(ms); }

    /// Read the settings and start serving if the user had turned the bridge on. Creates nothing when it is off.
    void load();

    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    State state() const { return m_state; }
    QString stateName() const;
    QString error() const { return m_error; }
    QString url() const;
    quint16 port() const { return m_server ? m_server->port() : m_port; }
    int clientCount() const { return m_server ? m_server->clientCount() : 0; }
    int activeClientCount() const { return m_server ? m_server->activeClientCount() : 0; }
    QStringList clientNames() const { return m_server ? m_server->clientNames() : QStringList(); }

    QStringList allowedOrigins() const { return m_origins; }
    QStringList allowedClients() const { return m_clients; }
    void setAllowedOrigins(const QStringList &origins);
    void setAllowedClients(const QStringList &names);
    void resetAllowed();

    ViewMath::Feel feel() const { return m_feel; }
    void setFeel(const ViewMath::Feel &feel);

Q_SIGNALS:
    void changed();

private:
    void startServer();
    void stopServer();
    void fail(const QString &why);
    void save() const;

    DaemonCore *m_core;
    std::unique_ptr<BridgeServer> m_server;
    QTimer m_retry;
    QString m_settingsPath, m_certDir, m_error;
    QHostAddress m_address{QStringLiteral("127.51.68.120")};
    quint16 m_port = 8181;
    QStringList m_origins, m_clients;
    ViewMath::Feel m_feel;
    State m_state = State::Off;
    bool m_enabled = false;
};
