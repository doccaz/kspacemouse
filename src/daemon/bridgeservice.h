// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "bridgeserver.h"
#include "daemoncore.h"
#include "profile.h"
#include "profileengine.h"

#include <QHostAddress>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <memory>
#include <optional>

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
    /// A command list in CommandTree::toJson() form, rebuilt from only the parts that are valid (empty if nothing is).
    static QJsonObject sanitizeTreeJson(const QJsonObject &tree);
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

    /// Which of a page's commands each button runs (see ButtonBindings); changes are saved and reach connected pages at once.
    const ButtonBindings &buttonBindings() const { return m_buttons; }
    bool setButton(const QString &application, const QString &context, int button, const CommandRef &command);
    bool clearButton(const QString &application, const QString &context, int button);
    /// The last command list each application registered, {name: CommandTree::toJson()}: still there when the page is
    /// closed, so buttons can be set up without it.
    QJsonObject commands() const { return m_commandCache; }
    /// Applications we know a useful button one for, in each context ("Onshape": Sketch in the Part Studio, ...).
    static QStringList suggestedApplications();
    /// Put the suggested buttons for \a application in place (other buttons are left alone). Needs the application's command
    /// list to have been seen. Returns whether anything changed.
    bool useSuggestedButtons(const QString &application);

    ViewMath::Feel feel() const { return m_feel; }
    void setFeel(const ViewMath::Feel &feel);
    /// The dead zone and curve the user chose for web CAD (saved), and what applies right now: the active profile's
    /// own values while it has some, else the saved ones.
    ViewMath::InputResponse baseResponse() const { return m_response; }
    ViewMath::InputResponse response() const;
    void setBaseResponse(const ViewMath::InputResponse &r);
    /// A profile's own dead zone and/or curve (each optional); the other half stays the saved one. Not saved.
    void setResponseOverride(std::optional<double> deadZone, std::optional<double> curve);
    /// Take the overrides from the focused profile (null: none).
    void setActiveProfile(const Profile *profile);
    /// Keep the override in step with the focused profile (and with edits saved to it).
    void followProfiles(ProfileEngine *engine);

Q_SIGNALS:
    void changed();

private:
    void startServer();
    void stopServer();
    void fail(const QString &why);
    void save() const;
    void loadCommandCache();
    void saveCommandCache() const;
    QString commandCachePath() const { return m_certDir + QStringLiteral("/commands.json"); }
    void rememberCommands(const QString &application, const QJsonObject &tree);
    bool applySuggestions(const QString &application);
    void seedSuggestions(const QString &application);

    DaemonCore *m_core;
    std::unique_ptr<BridgeServer> m_server;
    QTimer m_retry;
    QString m_settingsPath, m_certDir, m_error;
    QHostAddress m_address{QStringLiteral("127.51.68.120")};
    quint16 m_port = 8181;
    QStringList m_origins, m_clients;
    ViewMath::Feel m_feel;
    ViewMath::InputResponse m_response;
    std::optional<double> m_dzOverride, m_curveOverride;
    ButtonBindings m_buttons;
    QJsonObject m_commandCache;
    QStringList m_seeded; ///< applications whose suggested buttons were already considered, so clearing them is final
    State m_state = State::Off;
    bool m_enabled = false;
};
