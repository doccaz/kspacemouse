// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "daemoncore.h"
#include "profileengine.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QTimer>
#include <QObject>

/// Exposes DaemonCore on the session bus as org.kde.kspacemouse.Daemon at /KSpaceMouse.
class ProfileApplier;
class BridgeService;
class JoystickManager;
class ActionEngine;

class DaemonDBus : public QObject, public QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kspacemouse.Daemon")
    Q_PROPERTY(bool Connected READ connected)
    Q_PROPERTY(bool HasDevice READ hasDevice)
    Q_PROPERTY(QString DeviceName READ deviceName)
    Q_PROPERTY(int NumAxes READ numAxes)
    Q_PROPERTY(int NumButtons READ numButtons)
    Q_PROPERTY(bool Paused READ paused WRITE setPaused)
    Q_PROPERTY(QString ActiveProfile READ activeProfile)
    Q_PROPERTY(QStringList ActiveWindow READ activeWindow) // [appId, windowClass, title]
    // The web bridge (browser CAD such as Onshape). "unavailable" when the daemon was built or started without it.
    // What the buttons do on the desktop (key combinations, clicks); see ActionEngine.
    Q_PROPERTY(QString ButtonActions READ buttonActions)   // JSON: {button: {type: keys|click, ...}}
    Q_PROPERTY(bool ActionsAvailable READ actionsAvailable) // this daemon has an action engine
    Q_PROPERTY(QString ActionsError READ actionsError)     // why input cannot be sent, empty when it can
    Q_PROPERTY(bool BridgeEnabled READ bridgeEnabled WRITE setBridgeEnabled)
    Q_PROPERTY(QString BridgeState READ bridgeState) // off | listening | failed | unavailable
    Q_PROPERTY(QString BridgeError READ bridgeError)
    Q_PROPERTY(QString BridgeUrl READ bridgeUrl)
    Q_PROPERTY(QStringList BridgeClients READ bridgeClients) // names of connected pages' apps
    Q_PROPERTY(int BridgeActiveClients READ bridgeActiveClients)
    Q_PROPERTY(QStringList BridgeAllowedOrigins READ bridgeAllowedOrigins WRITE setBridgeAllowedOrigins)
    Q_PROPERTY(QStringList BridgeAllowedClients READ bridgeAllowedClients WRITE setBridgeAllowedClients)
    Q_PROPERTY(QString BridgeCommands READ bridgeCommands)             // JSON: {application: {activeSet, categories: [{name, commands: [{id, label}]}]}}
    Q_PROPERTY(QString BridgeButtonBindings READ bridgeButtonBindings) // JSON: {application: {context: {button: {category, id}}}}
    Q_PROPERTY(QStringList BridgeSuggestedApps READ bridgeSuggestedApps) // applications we can suggest buttons for
    Q_PROPERTY(double BridgePanSpeed READ bridgePanSpeed WRITE setBridgePanSpeed)   // 1 = as designed, limited to 0.1 .. 5
    Q_PROPERTY(double BridgeTurnSpeed READ bridgeTurnSpeed WRITE setBridgeTurnSpeed)
    Q_PROPERTY(double BridgeDeadZone READ bridgeDeadZone WRITE setBridgeDeadZone) // raw units, 0 = none
    Q_PROPERTY(double BridgeCurve READ bridgeCurve WRITE setBridgeCurve)          // 1 = linear
    Q_PROPERTY(double BridgeZoomSpeed READ bridgeZoomSpeed WRITE setBridgeZoomSpeed)
    // The puck as a virtual joystick for games. Settings apply and are saved at once; which profiles use it is in the profiles.
    Q_PROPERTY(bool JoystickAvailable READ joystickAvailable) // this daemon has the joystick feature
    Q_PROPERTY(bool JoystickAllowed READ joystickAllowed WRITE setJoystickAllowed) // the master switch
    Q_PROPERTY(bool JoystickActive READ joystickActive)       // on right now: allowed, and a profile that enables it is active
    Q_PROPERTY(QString JoystickError READ joystickError)      // why it does not work, empty when it does
    Q_PROPERTY(QString JoystickName READ joystickName)        // how the device introduces itself; change with SetJoystickIdentity
    Q_PROPERTY(int JoystickVendor READ joystickVendor)
    Q_PROPERTY(int JoystickProduct READ joystickProduct)
    Q_PROPERTY(int JoystickButtons READ joystickButtons)
public:
    explicit DaemonDBus(DaemonCore *core, QObject *parent = nullptr);
    /// Claims \a service and exports the object; false if the name is already owned.
    bool registerOn(const QDBusConnection &bus, const QString &service);
    /// Exports the object only; use when the bus name is already owned (e.g. by KDBusService).
    bool exportObject(const QDBusConnection &bus);

    bool connected() const { return m_core->isConnected(); }
    bool hasDevice() const { return m_core->hasDevice(); }
    QString deviceName() const { return m_core->deviceName(); }
    int numAxes() const { return m_core->numAxes(); }
    int numButtons() const { return m_core->numButtons(); }
    bool paused() const { return m_core->isPaused(); }
    QString activeProfile() const { return m_engine ? m_engine->activeProfileId() : QString(); }
    QStringList activeWindow() const;
    void setProfileEngine(ProfileEngine *engine);
    void setProfileApplier(ProfileApplier *applier) { m_applier = applier; }
    void setSuspendTimeout(int ms) { m_suspendTimer.setInterval(ms); }
    void setPaused(bool p) { m_core->setPaused(p); }

    void setBridgeService(BridgeService *bridge);
    void setJoystickManager(JoystickManager *joystick);
    bool joystickAvailable() const { return m_joystick != nullptr; }
    bool joystickAllowed() const;
    void setJoystickAllowed(bool allowed);
    bool joystickActive() const;
    QString joystickError() const;
    QString joystickName() const;
    int joystickVendor() const;
    int joystickProduct() const;
    int joystickButtons() const;
    void setActionEngine(ActionEngine *engine);
    QString buttonActions() const;
    QString actionsError() const;
    bool actionsAvailable() const { return m_actions != nullptr; }
    bool bridgeEnabled() const;
    void setBridgeEnabled(bool on);
    QString bridgeState() const;
    QString bridgeError() const;
    QString bridgeUrl() const;
    QStringList bridgeClients() const;
    int bridgeActiveClients() const;
    QStringList bridgeAllowedOrigins() const;
    void setBridgeAllowedOrigins(const QStringList &origins);
    QStringList bridgeAllowedClients() const;
    void setBridgeAllowedClients(const QStringList &names);
    QStringList bridgeSuggestedApps() const;
    QString bridgeCommands() const;
    QString bridgeButtonBindings() const;
    double bridgePanSpeed() const;
    double bridgeTurnSpeed() const;
    double bridgeDeadZone() const;
    double bridgeCurve() const;
    double bridgeZoomSpeed() const;
    void setBridgePanSpeed(double v);
    void setBridgeTurnSpeed(double v);
    void setBridgeDeadZone(double v);
    void setBridgeCurve(double v);
    void setBridgeZoomSpeed(double v);

public Q_SLOTS:
    Q_SCRIPTABLE void Reconnect() { m_core->reconnect(); }
    /// Called by the KWin tracker script whenever the focused window (or its title) changes.
    Q_SCRIPTABLE void ActiveWindowChanged(const QString &appId, const QString &windowClass, const QString &title);
    /// Put the user's own settings live (true) or let profiles apply again (false). The reply follows
    /// once spacenavd really holds the base, so a caller can save right after. Suspension ends by itself
    /// after a timeout in case the caller dies. Returns false if profiles are not available.
    Q_SCRIPTABLE bool SuspendProfiles(bool suspend);
    /// Back to the built-in lists of allowed websites and apps.
    Q_SCRIPTABLE void ResetBridgeAllowed();
    /// How the virtual joystick introduces itself (games and SDL look the ids up): a name of at most 79 bytes, a USB
    /// vendor and product (0..65535) and how many buttons it has (1..32). False, and nothing changes, if a number is out
    /// of range or there is no joystick feature. The device is made again under the new identity.
    Q_SCRIPTABLE bool SetJoystickIdentity(const QString &name, int vendor, int product, int buttons);
    /// Make a device button press keys or click: \a actionJson is {"type":"keys","keys":["ctrl","z"],"hold":false} or
    /// {"type":"click","button":"middle"}. False if it is not a valid action or nothing changed.
    Q_SCRIPTABLE bool SetButtonAction(int button, const QString &actionJson);
    Q_SCRIPTABLE bool ClearButtonAction(int button);
    /// Make a device button run a command of a web application (by its category and base id) in one of its contexts.
    /// False if the binding is not valid or nothing changed.
    Q_SCRIPTABLE bool SetButtonBinding(const QString &application, const QString &context, int button, const QString &category, const QString &commandId);
    /// Put the suggested buttons of a known application (such as Onshape) in place; false if none or nothing changed.
    Q_SCRIPTABLE bool UseSuggestedButtons(const QString &application);
    Q_SCRIPTABLE bool ClearButtonBinding(const QString &application, const QString &context, int button);

private:
    void notify(const QVariantMap &changed);
    DaemonCore *m_core;
    ProfileEngine *m_engine = nullptr;
    ProfileApplier *m_applier = nullptr;
    BridgeService *m_bridge = nullptr;
    JoystickManager *m_joystick = nullptr;
    ActionEngine *m_actions = nullptr;
    QTimer m_suspendTimer;
    QDBusConnection m_bus;
};
