// SPDX-License-Identifier: GPL-3.0-or-later
#include "daemoncore.h"
#include "daemondbus.h"

#include <KAboutData>
#include <KDBusService>
#include <KLocalizedString>
#include <KNotification>
#include <KStatusNotifierItem>

#include <QAction>
#include <QApplication>
#include <QCommandLineParser>
#include <QMenu>

static void updateTray(KStatusNotifierItem *tray, QAction *status, const DaemonCore &core)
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
    tray->setToolTip(QStringLiteral("input-mouse"), i18n("KSpaceMouse"), text);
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
    about.setupCommandLine(&parser);
    parser.addHelpOption();
    parser.process(app);
    about.processCommandLine(&parser);

    KDBusService service(KDBusService::Unique);

    DaemonCore core;
    if (parser.isSet(socketOpt)) core.setSocketPath(parser.value(socketOpt));

    DaemonDBus dbus(&core);
    if (!dbus.exportObject(QDBusConnection::sessionBus())) {
        qWarning("could not export /KSpaceMouse on the session bus");
    }

    KStatusNotifierItem tray(QStringLiteral("kspacemouse"));
    tray.setCategory(KStatusNotifierItem::Hardware);
    tray.setTitle(i18n("KSpaceMouse"));
    tray.setIconByName(QStringLiteral("input-mouse"));
    tray.setStandardActionsEnabled(false);

    auto *menu = new QMenu;
    QAction *statusAction = menu->addAction(QString());
    statusAction->setEnabled(false);
    menu->addSeparator();
    QAction *pauseAction = menu->addAction(QIcon::fromTheme(QStringLiteral("media-playback-pause")), i18n("Pause 3D mouse"));
    pauseAction->setCheckable(true);
    QAction *reconnectAction = menu->addAction(QIcon::fromTheme(QStringLiteral("view-refresh")), i18n("Reconnect to spacenavd"));
    menu->addSeparator();
    QAction *quitAction = menu->addAction(QIcon::fromTheme(QStringLiteral("application-exit")), i18n("Quit"));
    tray.setContextMenu(menu);

    QObject::connect(pauseAction, &QAction::toggled, &core, &DaemonCore::setPaused);
    QObject::connect(&core, &DaemonCore::pausedChanged, pauseAction, &QAction::setChecked);
    QObject::connect(reconnectAction, &QAction::triggered, &core, &DaemonCore::reconnect);
    QObject::connect(quitAction, &QAction::triggered, &app, &QApplication::quit);
    // Middle-click toggles pause, like a quick "mute".
    QObject::connect(&tray, &KStatusNotifierItem::secondaryActivateRequested, pauseAction, &QAction::toggle);

    bool hadDevice = false;
    auto refresh = [&] {
        updateTray(&tray, statusAction, core);
        if (core.hasDevice() != hadDevice) {
            hadDevice = core.hasDevice();
            auto *n = new KNotification(hadDevice ? QStringLiteral("deviceconnected") : QStringLiteral("devicedisconnected"));
            n->setComponentName(QStringLiteral("kspacemouse"));
            n->setTitle(i18n("3D mouse"));
            n->setText(hadDevice ? i18n("%1 connected", core.deviceName()) : i18n("3D mouse disconnected"));
            n->setIconName(QStringLiteral("input-mouse"));
            n->sendEvent();
        }
    };
    QObject::connect(&core, &DaemonCore::connectedChanged, &app, refresh);
    QObject::connect(&core, &DaemonCore::deviceInfoChanged, &app, refresh);
    QObject::connect(&core, &DaemonCore::pausedChanged, &app, refresh);

    updateTray(&tray, statusAction, core);
    core.start();
    return app.exec();
}
