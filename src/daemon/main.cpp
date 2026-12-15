// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "actionengine.h"
#include "bridgeservice.h"
#include "daemoncore.h"
#include "daemondbus.h"
#include "joystickmanager.h"
#include "kwintracker.h"
#include "profileapplier.h"
#include "profileengine.h"
#include "radialoverlay.h"
#include "uinputjoystick.h"
#include "uinputsender.h"

#include <QEventLoop>
#include <QTimer>

#include <KAboutData>
#include <KDBusService>
#include <KLocalizedString>
#include <KSignalHandler>
#include <KNotification>
#include <KStatusNotifierItem>

#include <QAction>
#include <QSignalBlocker>
#include <QApplication>
#include <QCommandLineParser>
#include <QFile>
#include <QStandardPaths>
#include <QMenu>
#include <QProcess>
#include <csignal>

static void updateTray(KStatusNotifierItem *tray, QAction *status, QAction *profile, const DaemonCore &core,
                       const ProfileEngine &engine)
{
    QString text;
    if (!core.isConnected())
        text = i18n("spacenavd is not running");
    else if (!core.hasDevice())
        text = i18n("No 3D mouse connected");
    else
        text = core.deviceName();
    if (core.isPaused()) text += i18n(" (paused)");

    status->setText(text);
    const Profile *p = engine.activeProfile();
    profile->setVisible(p != nullptr);
    if (p) profile->setText(i18n("Profile: %1", p->name.isEmpty() ? p->id : p->name));
    tray->setToolTip(QStringLiteral("kspacemouse"), i18n("KSpaceMouse"), text);
    const bool active = core.isConnected() && core.hasDevice() && !core.isPaused();
    tray->setStatus(active ? KStatusNotifierItem::Active : KStatusNotifierItem::Passive);
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);

    KLocalizedString::setApplicationDomain("kspacemouse");
    KAboutData about(QStringLiteral("kspacemouse"), i18n("KSpaceMouse"), QStringLiteral(KSPACEMOUSE_VERSION),
                     i18n("Background service for 3Dconnexion SpaceMouse devices"), KAboutLicense::GPL_V3);
    about.setDesktopFileName(QStringLiteral("org.kde.kspacemouse"));
    about.setOrganizationDomain("kde.org");
    KAboutData::setApplicationData(about);

    QCommandLineParser parser;
    QCommandLineOption socketOpt(QStringLiteral("socket"), i18n("spacenavd socket path (default: auto-detect)"),
                                 QStringLiteral("path"));
    parser.addOption(socketOpt);
    QCommandLineOption profilesOpt(QStringLiteral("profiles"), i18n("profiles file (default: ~/.config/kspacemouse/profiles.json)"),
                                   QStringLiteral("file"));
    QCommandLineOption scriptOpt(QStringLiteral("tracker-script"), i18n("KWin tracker script to load (default: installed copy)"),
                                 QStringLiteral("file"));
    parser.addOption(profilesOpt);
    parser.addOption(scriptOpt);
    about.setupCommandLine(&parser);
    // setupCommandLine() may already have added it (depends on the platform theme); adding twice logs a warning.
    if (!parser.helpText().contains(QLatin1String("--help"))) parser.addHelpOption();
    parser.process(app);
    about.processCommandLine(&parser);

    KDBusService service(KDBusService::Unique);

    DaemonCore core;
    if (parser.isSet(socketOpt)) core.setSocketPath(parser.value(socketOpt));

    ProfileEngine engine;
    engine.setStorePath(parser.isSet(profilesOpt) ? parser.value(profilesOpt) : ProfileEngine::defaultStorePath());
    if (!engine.reload()) qWarning("profiles: %s (continuing without profiles)", qPrintable(engine.lastError()));

    engine.setWatching(true); // the KCM edits profiles.json; follow it
    ProfileApplier applier(&core, &engine);
    DaemonDBus dbus(&core);
    dbus.setProfileEngine(&engine);
    dbus.setProfileApplier(&applier);
    BridgeService bridge(&core); // off unless the user turned it on; see the KCM's Bridge page
    dbus.setBridgeService(&bridge);
    bridge.followProfiles(&engine); // a profile may have its own dead zone and curve for the web
    // What the buttons do on the desktop. The virtual input device is only created the first time an action fires.
    UInputSender inputSender;
    ActionEngine actions(&core, &inputSender);
    actions.setBridgeOwnsButtons([&bridge] { return bridge.activeClientCount() > 0; }); // a page we are driving gets the buttons
    dbus.setActionEngine(&actions);
    RadialMenu radial(&core, &applier); // what a "radial menu" button opens
    actions.setRadialMenu(&radial);
    RadialOverlay radialOverlay(&radial); // its picture: hidden until the menu opens
    actions.setProfileButtons([&engine]() -> const ButtonOverrides * {
        const Profile *p = engine.activeProfile();
        return p ? &p->buttons : nullptr;
    });
    QObject::connect(&engine, &ProfileEngine::activeProfileChanged, &actions, [&actions](const QString &) { actions.profileChanged(); });
    QObject::connect(&engine, &ProfileEngine::profilesChanged, &actions, &ActionEngine::profileChanged);
    actions.load();
    // The puck as a virtual joystick for games: on only while a profile that enables it is active. The device is only
    // created when that first happens.
    UInputJoystick joystick;
    JoystickManager joystickManager(&core, &engine, &joystick);
    dbus.setJoystickManager(&joystickManager);
    joystickManager.load();
    actions.setJoystickOwnsButton([&joystickManager](int button) { return joystickManager.service()->ownsButton(button); });
    if (!dbus.exportObject(QDBusConnection::sessionBus())) {
        qWarning("could not export /KSpaceMouse on the session bus");
    }

    KStatusNotifierItem tray(QStringLiteral("kspacemouse"));
    tray.setCategory(KStatusNotifierItem::Hardware);
    tray.setTitle(i18n("KSpaceMouse"));
    tray.setIconByName(QStringLiteral("kspacemouse"));
    tray.setStandardActionsEnabled(false);
    // Lambdas that touch the tray or its menu hang off this, not off app: it is destroyed before the tray, so a signal
    // fired while bridge/core/engine are torn down (they outlive the tray) can no longer reach a deleted action.
    QObject trayScope;

    auto *menu = new QMenu;
    QAction *statusAction = menu->addAction(QString());
    statusAction->setEnabled(false);
    QAction *profileAction = menu->addAction(QString());
    profileAction->setEnabled(false);
    profileAction->setVisible(false);
    menu->addSeparator();
    QAction *pauseAction = menu->addAction(QIcon::fromTheme(QStringLiteral("media-playback-pause")), i18n("Pause 3D mouse"));
    pauseAction->setCheckable(true);
    QAction *bridgeAction = menu->addAction(QIcon::fromTheme(QStringLiteral("applications-internet")), i18n("Web bridge for browser CAD"));
    bridgeAction->setCheckable(true);
    QAction *reconnectAction = menu->addAction(QIcon::fromTheme(QStringLiteral("view-refresh")), i18n("Reconnect to spacenavd"));
    QAction *configureAction = menu->addAction(QIcon::fromTheme(QStringLiteral("configure")), i18n("Configure..."));
    menu->addSeparator();
    QAction *quitAction = menu->addAction(QIcon::fromTheme(QStringLiteral("application-exit")), i18n("Quit"));
    tray.setContextMenu(menu);

    // The settings page is a KCM; kcmshell6 opens just that page, without System Settings around it.
    QObject::connect(configureAction, &QAction::triggered, &trayScope, [] {
        QProcess::startDetached(QStringLiteral("kcmshell6"), {QStringLiteral("kcm_kspacemouse")});
    });
    // A left click does what the "Configure..." item does; without this it did nothing.
    QObject::connect(&tray, &KStatusNotifierItem::activateRequested, configureAction, &QAction::trigger);
    QObject::connect(pauseAction, &QAction::toggled, &core, &DaemonCore::setPaused);
    QObject::connect(&core, &DaemonCore::pausedChanged, pauseAction, &QAction::setChecked);
    QObject::connect(reconnectAction, &QAction::triggered, &core, &DaemonCore::reconnect);
    QObject::connect(bridgeAction, &QAction::toggled, &bridge, &BridgeService::setEnabled);
    auto showBridge = [&] {
        QSignalBlocker block(bridgeAction);
        bridgeAction->setChecked(bridge.enabled());
        switch (bridge.state()) {
        case BridgeService::State::Off: bridgeAction->setText(i18n("Web bridge for browser CAD")); break;
        case BridgeService::State::Listening:
            bridgeAction->setText(bridge.activeClientCount() > 0 ? i18n("Web bridge: driving %1 page(s)", bridge.activeClientCount()) : i18n("Web bridge: ready"));
            break;
        case BridgeService::State::Failed: bridgeAction->setText(i18n("Web bridge: cannot start")); break;
        }
        bridgeAction->setToolTip(bridge.error());
    };
    QObject::connect(&bridge, &BridgeService::changed, &trayScope, showBridge);
    QObject::connect(quitAction, &QAction::triggered, &app, &QApplication::quit);
    // Middle-click toggles pause, like a quick "mute".
    QObject::connect(&tray, &KStatusNotifierItem::secondaryActivateRequested, pauseAction, &QAction::toggle);

    bool hadDevice = false;
    auto refresh = [&] {
        updateTray(&tray, statusAction, profileAction, core, engine);
        if (core.hasDevice() != hadDevice) {
            hadDevice = core.hasDevice();
            auto *n = new KNotification(hadDevice ? QStringLiteral("deviceconnected") : QStringLiteral("devicedisconnected"));
            n->setComponentName(QStringLiteral("kspacemouse"));
            n->setTitle(i18n("3D mouse"));
            n->setText(hadDevice ? i18n("%1 connected", core.deviceName()) : i18n("3D mouse disconnected"));
            n->setIconName(QStringLiteral("kspacemouse"));
            n->sendEvent();
        }
    };
    QObject::connect(&core, &DaemonCore::connectedChanged, &trayScope, refresh);
    QObject::connect(&core, &DaemonCore::deviceInfoChanged, &trayScope, refresh);
    QObject::connect(&core, &DaemonCore::pausedChanged, &trayScope, refresh);

    QObject::connect(&engine, &ProfileEngine::activeProfileChanged, &trayScope, refresh);
    QObject::connect(&engine, &ProfileEngine::profilesChanged, &trayScope, refresh);

    // Per-application profiles: let a small KWin script tell us which window has focus.
    KWinTracker tracker(QDBusConnection::sessionBus());
    QObject::connect(&tracker, &KWinTracker::failed, &app, [](const QString &m) { qWarning("kwin tracker: %s", qPrintable(m)); });
    QString script = parser.value(scriptOpt);
    if (script.isEmpty())
        script = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("kspacemouse/kspacemouse-tracker.js"));
    if (script.isEmpty() && QFile::exists(QStringLiteral(KSPACEMOUSE_DEV_SCRIPT))) script = QStringLiteral(KSPACEMOUSE_DEV_SCRIPT);
    if (script.isEmpty()) qWarning("kwin tracker script not found; per-application profiles are disabled");
    else tracker.start(script);

    // Quit cleanly on SIGTERM/SIGINT (systemd stop, Ctrl+C) and take our script out of KWin on the way.
    KSignalHandler::self()->watchSignal(SIGTERM);
    KSignalHandler::self()->watchSignal(SIGINT);
    QObject::connect(KSignalHandler::self(), &KSignalHandler::signalReceived, &app, &QApplication::quit);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &tracker, &KWinTracker::stop);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &actions, &ActionEngine::releaseAll); // never leave a key stuck down
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &app, [&joystickManager] { joystickManager.service()->setEnabled(false); }); // nor a stick pushed over
    // Leave spacenavd as we found it: put the user's own settings back before exiting (bounded wait).
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &app, [&applier] {
        QEventLoop loop;
        QTimer limit;
        limit.setSingleShot(true);
        QObject::connect(&limit, &QTimer::timeout, &loop, &QEventLoop::quit);
        QObject::connect(&applier, &ProfileApplier::idle, &loop, &QEventLoop::quit);
        applier.release();
        limit.start(1000);
        loop.exec();
    });

    updateTray(&tray, statusAction, profileAction, core, engine);
    bridge.load();
    showBridge();
    core.start();
    return app.exec();
}
