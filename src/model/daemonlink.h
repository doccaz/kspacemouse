// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QDBusServiceWatcher>
#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <functional>

/// How the KCM talks to kspacemouse-daemon over the session bus: whether it runs, which window has
/// focus (so a profile can be matched to "the window I'm in"), and suspending profiles around Save.
class DaemonLink : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool running READ isRunning NOTIFY runningChanged)
    Q_PROPERTY(QString activeAppId READ activeAppId NOTIFY activeWindowChanged)
    Q_PROPERTY(QString activeClass READ activeClass NOTIFY activeWindowChanged)
    Q_PROPERTY(QString activeTitle READ activeTitle NOTIFY activeWindowChanged)
    Q_PROPERTY(QString activeProfile READ activeProfile NOTIFY activeProfileChanged)
    Q_PROPERTY(bool picking READ isPicking NOTIFY pickingChanged)
    Q_PROPERTY(bool bridgeAvailable READ bridgeAvailable NOTIFY bridgeChanged)
    Q_PROPERTY(bool bridgeEnabled READ bridgeEnabled NOTIFY bridgeChanged)
    Q_PROPERTY(QString bridgeState READ bridgeState NOTIFY bridgeChanged)
    Q_PROPERTY(QString bridgeError READ bridgeError NOTIFY bridgeChanged)
    Q_PROPERTY(QString bridgeUrl READ bridgeUrl NOTIFY bridgeChanged)
    Q_PROPERTY(QStringList bridgeClients READ bridgeClients NOTIFY bridgeChanged)
    Q_PROPERTY(int bridgeActiveClients READ bridgeActiveClients NOTIFY bridgeChanged)
    Q_PROPERTY(QStringList bridgeAllowedOrigins READ bridgeAllowedOrigins NOTIFY bridgeChanged)
    Q_PROPERTY(QStringList bridgeAllowedClients READ bridgeAllowedClients NOTIFY bridgeChanged)
    // The puck as a virtual joystick for games; it lives in the daemon, so these mirror it and send changes there.
    Q_PROPERTY(bool joystickAvailable READ joystickAvailable NOTIFY joystickChanged)
    Q_PROPERTY(bool joystickAllowed READ joystickAllowed NOTIFY joystickChanged)
    Q_PROPERTY(bool joystickActive READ joystickActive NOTIFY joystickChanged)
    Q_PROPERTY(QString joystickError READ joystickError NOTIFY joystickChanged)
    Q_PROPERTY(QString joystickName READ joystickName NOTIFY joystickChanged)
    Q_PROPERTY(int joystickVendor READ joystickVendor NOTIFY joystickChanged)
    Q_PROPERTY(int joystickProduct READ joystickProduct NOTIFY joystickChanged)
    Q_PROPERTY(int joystickButtons READ joystickButtons NOTIFY joystickChanged)
    Q_PROPERTY(QVariantList joystickPresets READ joystickPresets CONSTANT) ///< [{label, name, vendor, product}]
    Q_PROPERTY(bool actionsAvailable READ actionsAvailable NOTIFY bridgeChanged)
    Q_PROPERTY(QVariantMap buttonActions READ buttonActions NOTIFY bridgeChanged)  ///< {button: {type, keys|button, hold}}
    Q_PROPERTY(QString actionsError READ actionsError NOTIFY bridgeChanged)
    Q_PROPERTY(QStringList bridgeSuggestedApps READ bridgeSuggestedApps NOTIFY bridgeChanged)
    Q_PROPERTY(QVariantMap bridgeCommands READ bridgeCommands NOTIFY bridgeChanged)               ///< {application: {activeSet, categories: [...]}}
    Q_PROPERTY(QVariantMap bridgeButtonBindings READ bridgeButtonBindings NOTIFY bridgeChanged)   ///< {application: {context: {button: {category, id}}}}
    Q_PROPERTY(double bridgePanSpeed READ bridgePanSpeed NOTIFY bridgeChanged)
    Q_PROPERTY(double bridgeTurnSpeed READ bridgeTurnSpeed NOTIFY bridgeChanged)
    Q_PROPERTY(double bridgeZoomSpeed READ bridgeZoomSpeed NOTIFY bridgeChanged)
    Q_PROPERTY(double bridgeDeadZone READ bridgeDeadZone NOTIFY bridgeChanged)
    Q_PROPERTY(double bridgeCurve READ bridgeCurve NOTIFY bridgeChanged)
public:
    explicit DaemonLink(QObject *parent = nullptr);

    void setService(const QString &name) { m_service = name; }
    /// Identifiers of the KCM's own window (app id / class); focusing it never completes a pick.
    void setOwnIds(const QStringList &ids) { m_ownIds = ids; }
    void start();

    bool isRunning() const { return m_running; }
    QString activeAppId() const { return m_window.value(0); }
    QString activeClass() const { return m_window.value(1); }
    QString activeTitle() const { return m_window.value(2); }
    QString activeProfile() const { return m_profile; }
    bool isPicking() const { return m_picking; }

    // The web bridge lives in the daemon; these mirror it and send changes there.
    bool bridgeAvailable() const { return m_running && bridgeState() != QLatin1String("unavailable"); }
    bool bridgeEnabled() const { return m_bridge.value(QStringLiteral("BridgeEnabled")).toBool(); }
    QString bridgeState() const { return m_running ? m_bridge.value(QStringLiteral("BridgeState"), QStringLiteral("unavailable")).toString() : QStringLiteral("unavailable"); }
    QString bridgeError() const { return m_bridge.value(QStringLiteral("BridgeError")).toString(); }
    QString bridgeUrl() const { return m_bridge.value(QStringLiteral("BridgeUrl")).toString(); }
    QStringList bridgeClients() const { return m_bridge.value(QStringLiteral("BridgeClients")).toStringList(); }
    int bridgeActiveClients() const { return m_bridge.value(QStringLiteral("BridgeActiveClients")).toInt(); }
    QStringList bridgeAllowedOrigins() const { return m_bridge.value(QStringLiteral("BridgeAllowedOrigins")).toStringList(); }
    QStringList bridgeAllowedClients() const { return m_bridge.value(QStringLiteral("BridgeAllowedClients")).toStringList(); }
    bool joystickAvailable() const { return m_running && m_bridge.value(QStringLiteral("JoystickAvailable")).toBool(); }
    bool joystickAllowed() const { return m_bridge.value(QStringLiteral("JoystickAllowed")).toBool(); }
    bool joystickActive() const { return m_bridge.value(QStringLiteral("JoystickActive")).toBool(); }
    QString joystickError() const { return m_bridge.value(QStringLiteral("JoystickError")).toString(); }
    QString joystickName() const { return m_bridge.value(QStringLiteral("JoystickName")).toString(); }
    int joystickVendor() const { return m_bridge.value(QStringLiteral("JoystickVendor")).toInt(); }
    int joystickProduct() const { return m_bridge.value(QStringLiteral("JoystickProduct")).toInt(); }
    int joystickButtons() const { return m_bridge.value(QStringLiteral("JoystickButtons")).toInt(); }
    /// Joysticks games and SDL already know, so the virtual one is taken for a plain stick (and not for a gamepad with triggers).
    static QVariantList joystickPresets();
    Q_INVOKABLE void startDaemon(); ///< through its systemd user unit, else by running it directly
    Q_INVOKABLE void setJoystickAllowed(bool allowed);
    /// How the virtual joystick introduces itself; ids 0..65535, buttons 1..32. Takes effect at once in the daemon.
    Q_INVOKABLE void setJoystickIdentity(const QString &name, int vendor, int product, int buttons);
    bool actionsAvailable() const { return m_running && m_bridge.value(QStringLiteral("ActionsAvailable")).toBool(); }
    QVariantMap buttonActions() const;
    QString actionsError() const { return m_bridge.value(QStringLiteral("ActionsError")).toString(); }
    /// Make \a button press a key combination typed as "ctrl+shift+z". Returns why it is not valid, or an empty string.
    Q_INVOKABLE QString setKeysAction(int button, const QString &keyText, bool hold);
    /// Make \a button click ("left", "middle" or "right"). Returns why it is not valid, or an empty string.
    Q_INVOKABLE QString setClickAction(int button, const QString &mouseButton, bool hold);
    Q_INVOKABLE QString setScrollAction(int button, const QString &direction, int notches, bool hold);
    Q_INVOKABLE QString setRunAction(int button, const QString &commandText);
    Q_INVOKABLE QString setMacroAction(int button, const QString &macroText);
    /// A radial menu from the editor's slice specs (see RadialSpec); returns what is wrong, or empty.
    Q_INVOKABLE QString setRadialAction(int button, const QVariantList &slots, int slotCount, bool flick);
    Q_INVOKABLE QString commandTextProblem(const QString &text) const;
    Q_INVOKABLE QString macroTextProblem(const QString &text) const;
    Q_INVOKABLE void clearButtonAction(int button);
    Q_INVOKABLE QString keyTextProblem(const QString &keyText) const; ///< empty if valid
    QStringList bridgeSuggestedApps() const { return m_bridge.value(QStringLiteral("BridgeSuggestedApps")).toStringList(); }
    Q_INVOKABLE void useSuggestedButtons(const QString &application);
    QVariantMap bridgeCommands() const;
    QVariantMap bridgeButtonBindings() const;
    Q_INVOKABLE void setBridgeButton(const QString &application, const QString &context, int button, const QString &category, const QString &commandId);
    Q_INVOKABLE void clearBridgeButton(const QString &application, const QString &context, int button);
    double bridgePanSpeed() const { return m_bridge.value(QStringLiteral("BridgePanSpeed"), 1.0).toDouble(); }
    double bridgeTurnSpeed() const { return m_bridge.value(QStringLiteral("BridgeTurnSpeed"), 1.0).toDouble(); }
    double bridgeDeadZone() const { return m_bridge.value(QStringLiteral("BridgeDeadZone"), 0.0).toDouble(); }
    double bridgeCurve() const { return m_bridge.value(QStringLiteral("BridgeCurve"), 1.0).toDouble(); }
    double bridgeZoomSpeed() const { return m_bridge.value(QStringLiteral("BridgeZoomSpeed"), 1.0).toDouble(); }
    Q_INVOKABLE void setBridgePanSpeed(double v);
    Q_INVOKABLE void setBridgeTurnSpeed(double v);
    Q_INVOKABLE void setBridgeZoomSpeed(double v);
    Q_INVOKABLE void setBridgeDeadZone(double v);
    Q_INVOKABLE void setBridgeCurve(double v);
    Q_INVOKABLE void setBridgeEnabled(bool on);
    Q_INVOKABLE void setBridgeAllowedOrigins(const QStringList &origins);
    Q_INVOKABLE void setBridgeAllowedClients(const QStringList &names);
    Q_INVOKABLE void resetBridgeAllowed();

    /// Wait for focus to move to another application and report it through windowPicked().
    Q_INVOKABLE void startPicking();
    Q_INVOKABLE void cancelPicking();

    /// Put the user's own settings live (true) or let profiles apply again (false); \a done(ok) runs
    /// asynchronously, after the daemon has restored the settings. ok is false without a daemon.
    void suspendProfiles(bool suspend, std::function<void(bool ok)> done);

Q_SIGNALS:
    void runningChanged();
    void activeWindowChanged();
    void activeProfileChanged();
    void pickingChanged();
    void bridgeChanged();
    void joystickChanged();
    void windowPicked(const QString &appId, const QString &windowClass, const QString &title);

private Q_SLOTS:
    void onPropertiesChanged(const QString &iface, const QVariantMap &changed, const QStringList &invalidated);

private:
    void refresh();
    void setRunning(bool r);
    void applyWindow(const QStringList &w);
    void setDaemonProperty(const QString &name, const QVariant &value);
    void callDaemon(const QString &method, const QVariantList &args);
    void applyBridge(const QVariantMap &props);
    bool isOwn(const QStringList &w) const;

    QString m_service = QStringLiteral("org.kde.kspacemouse");
    QStringList m_ownIds;
    QStringList m_window;
    QString m_profile;
    QVariantMap m_bridge;
    QDBusServiceWatcher m_watcher;
    bool m_running = false, m_picking = false, m_started = false;
};
