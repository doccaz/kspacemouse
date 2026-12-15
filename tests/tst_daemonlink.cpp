// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// DaemonLink: how the KCM talks to kspacemouse-daemon (window feed, window picking, suspending profiles).
#include "actionengine.h"
#include "bridgeservice.h"
#include "daemoncore.h"
#include "daemondbus.h"
#include "daemonlink.h"
#include "fakejoystick.h"
#include "fakespnavserver.h"
#include "joystickmanager.h"
#include "profileapplier.h"
#include "profileengine.h"

#include <QDBusConnection>
#include <QSignalSpy>
#include <filesystem>
#include <QTemporaryDir>
#include <QTest>

using namespace Spnav;

struct SilentSender : InputSender {
    bool available() override { return true; }
    QString error() const override { return QString(); }
    void press(int) override {}
    void release(int) override {}
};

struct JoystickRig {
    FakeJoystick joy;
    std::unique_ptr<JoystickManager> manager;
};

class TstDaemonLink : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    QTemporaryDir dir;
    DaemonCore *core = nullptr;
    ProfileEngine *engine = nullptr;
    ProfileApplier *applier = nullptr;
    DaemonDBus *dbus = nullptr;
    DaemonLink *link = nullptr;
    QString service;

    static WindowInfo win(const QString &appId, const QString &cls = {}, const QString &title = QStringLiteral("t")) { return {appId, cls, title}; }
    void startDaemon()
    {
        QVERIFY(dbus->registerOn(QDBusConnection::sessionBus(), service));
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (!QDBusConnection::sessionBus().isConnected()) QSKIP("no session bus (run via dbus-run-session)");
        service = QStringLiteral("org.kde.kspacemouse.linktest%1").arg(QCoreApplication::applicationPid());
    }
    void init()
    {
        QVERIFY(server.listen());
        server.config = {};
        server.useConfigModel();
        server.setStringReply(DevName, "SpaceMouse Test");
        core = new DaemonCore(this);
        core->setSocketPath(server.path());
        core->setReconnectInterval(50);
        engine = new ProfileEngine(this);
        engine->setStorePath(dir.filePath(QStringLiteral("p.json")));
        applier = new ProfileApplier(core, engine, this);
        dbus = new DaemonDBus(core, this);
        dbus->setProfileEngine(engine);
        dbus->setProfileApplier(applier);
        link = new DaemonLink(this);
        link->setService(service);
        link->setOwnIds({QStringLiteral("org.kde.kcmshell6"), QStringLiteral("kcmshell6"), QStringLiteral("systemsettings")});
    }
    void cleanup()
    {
        delete link; delete dbus; delete applier; delete engine; delete core;
        link = nullptr; dbus = nullptr; applier = nullptr; engine = nullptr; core = nullptr;
        QDBusConnection::sessionBus().unregisterService(service);
        server.stopListening();
    }

    void reportsWhetherTheDaemonIsRunning()
    {
        link->start();
        QTest::qWait(100);
        QVERIFY(!link->isRunning());
        QSignalSpy spy(link, &DaemonLink::runningChanged);
        startDaemon();
        QTRY_VERIFY(link->isRunning());
        QVERIFY(spy.count() >= 1);
        QDBusConnection::sessionBus().unregisterService(service);
        QTRY_VERIFY(!link->isRunning());
    }

    void readsAndFollowsTheActiveWindow()
    {
        engine->setActiveWindow(win(QStringLiteral("org.blender.Blender"), QStringLiteral("blender"), QStringLiteral("Untitled")));
        startDaemon();
        link->start();
        QTRY_COMPARE(link->activeAppId(), QStringLiteral("org.blender.Blender"));
        QCOMPARE(link->activeClass(), QStringLiteral("blender"));
        QCOMPARE(link->activeTitle(), QStringLiteral("Untitled"));
        engine->setActiveWindow(win(QStringLiteral("org.freecad.FreeCAD"), QStringLiteral("FreeCAD"), QStringLiteral("Part")));
        QTRY_COMPARE(link->activeAppId(), QStringLiteral("org.freecad.FreeCAD"));
        QCOMPARE(link->activeTitle(), QStringLiteral("Part"));
    }

    void pickingTakesTheNextWindowThatIsNotTheKcm()
    {
        startDaemon();
        link->start();
        QTRY_VERIFY(link->isRunning());
        QSignalSpy picked(link, &DaemonLink::windowPicked);
        link->startPicking();
        QVERIFY(link->isPicking());
        engine->setActiveWindow(win(QStringLiteral("org.kde.kcmshell6"), QStringLiteral("kcmshell6")));
        QTest::qWait(150);
        QCOMPARE(picked.count(), 0); // that is us
        QVERIFY(link->isPicking());
        engine->setActiveWindow(win(QStringLiteral("org.blender.Blender"), QStringLiteral("blender"), QStringLiteral("Cube")));
        QTRY_COMPARE(picked.count(), 1);
        QCOMPARE(picked.at(0).at(0).toString(), QStringLiteral("org.blender.Blender"));
        QCOMPARE(picked.at(0).at(1).toString(), QStringLiteral("blender"));
        QVERIFY(!link->isPicking());
        engine->setActiveWindow(win(QStringLiteral("org.freecad.FreeCAD"), QStringLiteral("FreeCAD")));
        QTest::qWait(150);
        QCOMPARE(picked.count(), 1); // one pick per request
    }

    void pickingIgnoresWhateverWasAlreadyFocusedWhenItStarted()
    {
        engine->setActiveWindow(win(QStringLiteral("org.blender.Blender"), QStringLiteral("blender")));
        startDaemon();
        link->start();
        QTRY_COMPARE(link->activeAppId(), QStringLiteral("org.blender.Blender"));
        QSignalSpy picked(link, &DaemonLink::windowPicked);
        link->startPicking();
        QTest::qWait(150);
        QCOMPARE(picked.count(), 0); // only a *change* of focus counts
    }

    void aWindowWithoutAnAppIdIsIdentifiedByItsClass()
    {
        startDaemon();
        link->start();
        QTRY_VERIFY(link->isRunning());
        QSignalSpy picked(link, &DaemonLink::windowPicked);
        link->startPicking();
        engine->setActiveWindow(win(QString(), QStringLiteral("xterm")));
        QTRY_COMPARE(picked.count(), 1);
        QCOMPARE(picked.at(0).at(1).toString(), QStringLiteral("xterm"));
    }

    void ourOwnWindowNeverCountsEvenInADifferentCase()
    {
        startDaemon();
        link->start();
        QTRY_VERIFY(link->isRunning());
        QSignalSpy picked(link, &DaemonLink::windowPicked);
        link->startPicking();
        engine->setActiveWindow(win(QStringLiteral("SystemSettings"), QStringLiteral("systemsettings")));
        QTest::qWait(150);
        QCOMPARE(picked.count(), 0);
    }

    void pickingCanBeCancelled()
    {
        startDaemon();
        link->start();
        QTRY_VERIFY(link->isRunning());
        QSignalSpy picked(link, &DaemonLink::windowPicked);
        link->startPicking();
        link->cancelPicking();
        QVERIFY(!link->isPicking());
        engine->setActiveWindow(win(QStringLiteral("org.blender.Blender"), QStringLiteral("blender")));
        QTest::qWait(150);
        QCOMPARE(picked.count(), 0);
    }

    void withoutAWindowFeedNothingIsPickedAndNothingBreaks()
    {
        link->start();
        QSignalSpy picked(link, &DaemonLink::windowPicked);
        link->startPicking(); // daemon not running
        QVERIFY(!link->isPicking()); // nothing to wait for
        QTest::qWait(100);
        QCOMPARE(picked.count(), 0);
    }

    void aDaemonRestartIsNotAFocusChange()
    {
        engine->setActiveWindow(win(QStringLiteral("org.blender.Blender"), QStringLiteral("blender")));
        startDaemon();
        link->start();
        QTRY_COMPARE(link->activeAppId(), QStringLiteral("org.blender.Blender"));
        QSignalSpy picked(link, &DaemonLink::windowPicked);
        link->startPicking();
        QDBusConnection::sessionBus().unregisterService(service);
        QTRY_VERIFY(!link->isRunning());
        QVERIFY(QDBusConnection::sessionBus().registerService(service)); // it comes back and reports the focused window: state, not a change
        QTRY_VERIFY(link->isRunning());
        QTRY_COMPARE(link->activeAppId(), QStringLiteral("org.blender.Blender"));
        QTest::qWait(150);
        QCOMPARE(picked.count(), 0);
    }

    void pickingStopsWhenTheDaemonGoesAway()
    {
        startDaemon();
        link->start();
        QTRY_VERIFY(link->isRunning());
        link->startPicking();
        QVERIFY(link->isPicking());
        QDBusConnection::sessionBus().unregisterService(service);
        QTRY_VERIFY(!link->isRunning());
        QVERIFY(!link->isPicking());
    }

    // ---- the web bridge, as the KCM sees it ----
    std::unique_ptr<BridgeService> attachBridge()
    {
        auto b = std::make_unique<BridgeService>(core);
        b->setSettingsPath(dir.filePath(QStringLiteral("bridge.json")));
        b->setCertificateDir(dir.filePath(QStringLiteral("certs")));
        b->setListenAddress(QHostAddress::LocalHost, 0);
        b->load();
        dbus->setBridgeService(b.get());
        return b;
    }

    // ---- the virtual joystick, as the KCM sees it ----
    std::unique_ptr<JoystickRig> attachJoystick()
    {
        auto r = std::make_unique<JoystickRig>();
        r->manager = std::make_unique<JoystickManager>(core, engine, &r->joy);
        r->manager->setSettingsPath(dir.filePath(QStringLiteral("joystick.json")));
        QFile::remove(dir.filePath(QStringLiteral("joystick.json")));
        r->manager->load();
        dbus->setJoystickManager(r->manager.get());
        return r;
    }

    void theJoystickIsNotAvailableWithoutADaemonAndCallsAreHarmless()
    {
        link->start();
        QTest::qWait(100);
        QVERIFY(!link->joystickAvailable());
        QVERIFY(!link->joystickAllowed());
        link->setJoystickAllowed(true);
        link->setJoystickIdentity(QStringLiteral("X"), 1, 2, 3);
        QVERIFY(link->joystickName().isEmpty());
    }

    void aDaemonWithoutAJoystickSaysUnavailable()
    {
        startDaemon();
        link->start();
        QTRY_VERIFY(link->isRunning());
        QVERIFY(!link->joystickAvailable());
    }

    void readsTheJoystickWhenItConnects()
    {
        auto rig = attachJoystick();
        startDaemon();
        link->start();
        QTRY_VERIFY(link->joystickAvailable());
        QVERIFY(link->joystickAllowed());
        QVERIFY(!link->joystickActive());
        QCOMPARE(link->joystickName(), JoystickIdentity().name);
        QCOMPARE(link->joystickVendor(), 0x046d);
        QCOMPARE(link->joystickProduct(), 0xc214);
        QCOMPARE(link->joystickButtons(), 12);
        QVERIFY(link->joystickError().isEmpty());
    }

    void theMasterSwitchAndIdentityReachTheDaemon()
    {
        auto rig = attachJoystick();
        startDaemon();
        link->start();
        QTRY_VERIFY(link->joystickAvailable());
        QSignalSpy spy(link, &DaemonLink::joystickChanged);
        link->setJoystickIdentity(QStringLiteral("My Stick"), 0x044f, 0xb10a, 20);
        QTRY_COMPARE(link->joystickName(), QStringLiteral("My Stick"));
        QCOMPARE(link->joystickVendor(), 0x044f);
        QCOMPARE(link->joystickProduct(), 0xb10a);
        QCOMPARE(link->joystickButtons(), 20);
        QCOMPARE(rig->manager->identity().vendor, quint16(0x044f)); // really reached the daemon
        QVERIFY(spy.count() >= 1);
        link->setJoystickAllowed(false);
        QTRY_VERIFY(!link->joystickAllowed());
        QVERIFY(!rig->manager->allowed());
    }

    void followsTheJoysticksActiveStateAndError()
    {
        auto rig = attachJoystick();
        Profile p;
        p.id = QStringLiteral("x4");
        p.name = QStringLiteral("x4");
        p.appIds = {QStringLiteral("x4")};
        p.joystick.enabled = true;
        ProfileSet set;
        set.profiles = {p};
        QVERIFY(engine->setProfiles(set));
        startDaemon();
        link->start();
        QTRY_VERIFY(link->joystickAvailable());
        engine->setActiveWindow(win(QStringLiteral("x4")));
        QTRY_VERIFY(link->joystickActive());
        engine->setActiveWindow(win(QStringLiteral("other")));
        QTRY_VERIFY(!link->joystickActive());
        rig->joy.ok = false;
        engine->setActiveWindow(win(QStringLiteral("x4")));
        QTRY_COMPARE(link->joystickError(), rig->joy.why);
    }

    void theJoystickGoesAwayWhenTheDaemonDoes()
    {
        auto rig = attachJoystick();
        startDaemon();
        link->start();
        QTRY_VERIFY(link->joystickAvailable());
        QSignalSpy spy(link, &DaemonLink::joystickChanged);
        QDBusConnection::sessionBus().unregisterService(service);
        QTRY_VERIFY(!link->isRunning());
        QVERIFY(!link->joystickAvailable());
        QVERIFY(link->joystickName().isEmpty());
        QVERIFY(spy.count() >= 1);
    }

    void thePresetsAreTheJoysticksSdlKnows()
    {
        const QVariantList presets = DaemonLink::joystickPresets();
        QVERIFY(presets.size() >= 3);
        const QVariantMap first = presets.first().toMap();
        QCOMPARE(first.value(QStringLiteral("vendor")).toInt(), 0x046d);
        QCOMPARE(first.value(QStringLiteral("product")).toInt(), 0xc214);
        for (const QVariant &v : presets) {
            const QVariantMap m = v.toMap();
            QVERIFY(!m.value(QStringLiteral("label")).toString().isEmpty());
            QVERIFY(!m.value(QStringLiteral("name")).toString().isEmpty());
            QVERIFY(m.value(QStringLiteral("vendor")).toInt() > 0 && m.value(QStringLiteral("vendor")).toInt() <= 0xffff);
            QVERIFY(m.value(QStringLiteral("product")).toInt() > 0 && m.value(QStringLiteral("product")).toInt() <= 0xffff);
        }
    }

    void theBridgeIsNotAvailableWithoutADaemon()
    {
        link->start();
        QTest::qWait(100);
        QVERIFY(!link->bridgeAvailable());
        link->setBridgeEnabled(true); // harmless
        link->setBridgeAllowedOrigins({QStringLiteral("https://x.example")});
        link->resetBridgeAllowed();
        QCOMPARE(link->bridgeState(), QStringLiteral("unavailable"));
    }

    void aDaemonWithoutABridgeSaysUnavailable()
    {
        startDaemon();
        link->start();
        QTRY_VERIFY(link->isRunning());
        QVERIFY(!link->bridgeAvailable());
    }

    void readsTheBridgeStateWhenItConnects()
    {
        auto bridge = attachBridge();
        startDaemon();
        link->start();
        QTRY_VERIFY(link->bridgeAvailable());
        QCOMPARE(link->bridgeState(), QStringLiteral("off"));
        QVERIFY(!link->bridgeEnabled());
        QCOMPARE(link->bridgeAllowedOrigins(), BridgeService::defaultOrigins());
        QCOMPARE(link->bridgeAllowedClients(), BridgeService::defaultClients());
    }

    void turningTheBridgeOnAndOffFromTheKcm()
    {
        auto bridge = attachBridge();
        startDaemon();
        link->start();
        QTRY_VERIFY(link->bridgeAvailable());
        QSignalSpy spy(link, &DaemonLink::bridgeChanged);
        link->setBridgeEnabled(true);
        QTRY_COMPARE(link->bridgeState(), QStringLiteral("listening"));
        QVERIFY(link->bridgeEnabled());
        QVERIFY(link->bridgeUrl().startsWith(QStringLiteral("https://")));
        QVERIFY(spy.count() >= 1);
        QVERIFY(bridge->enabled()); // really reached the daemon
        link->setBridgeEnabled(false);
        QTRY_COMPARE(link->bridgeState(), QStringLiteral("off"));
        QVERIFY(!link->bridgeEnabled());
    }

    void connectedPagesAndFailuresShowUp()
    {
        auto bridge = attachBridge();
        startDaemon();
        link->start();
        QTRY_VERIFY(link->bridgeAvailable());
        link->setBridgeEnabled(true);
        QTRY_COMPARE(link->bridgeState(), QStringLiteral("listening"));
        QCOMPARE(link->bridgeClients().size(), 0);
        QCOMPARE(link->bridgeActiveClients(), 0);
        bridge->setEnabled(false);
        qputenv("KSPACEMOUSE_OPENSSL", "/nonexistent/openssl");
        std::filesystem::remove_all(dir.filePath(QStringLiteral("certs")).toStdString());
        bridge->setEnabled(true);
        qunsetenv("KSPACEMOUSE_OPENSSL");
        QTRY_COMPARE(link->bridgeState(), QStringLiteral("failed"));
        QVERIFY(link->bridgeError().contains(QStringLiteral("openssl")));
    }

    void editingTheAllowedListsReachesTheDaemonAndComesBackCleaned()
    {
        auto bridge = attachBridge();
        startDaemon();
        link->start();
        QTRY_VERIFY(link->bridgeAvailable());
        link->setBridgeAllowedOrigins({QStringLiteral("https://a.example"), QStringLiteral("*")});
        QTRY_COMPARE(link->bridgeAllowedOrigins(), QStringList{QStringLiteral("https://a.example")});
        QCOMPARE(bridge->allowedOrigins(), QStringList{QStringLiteral("https://a.example")});
        link->setBridgeAllowedClients({QStringLiteral("My CAD")});
        QTRY_COMPARE(link->bridgeAllowedClients(), QStringList{QStringLiteral("My CAD")});
        link->resetBridgeAllowed();
        QTRY_COMPARE(link->bridgeAllowedOrigins(), BridgeService::defaultOrigins());
        QCOMPARE(link->bridgeAllowedClients(), BridgeService::defaultClients());
    }

    void theSpeedsCanBeReadAndSetFromTheKcm()
    {
        auto bridge = attachBridge();
        startDaemon();
        link->start();
        QTRY_VERIFY(link->bridgeAvailable());
        QCOMPARE(link->bridgePanSpeed(), 1.0);
        link->setBridgePanSpeed(0.4);
        link->setBridgeTurnSpeed(2.5);
        link->setBridgeZoomSpeed(0.75);
        QTRY_COMPARE(link->bridgePanSpeed(), 0.4);
        QTRY_COMPARE(link->bridgeTurnSpeed(), 2.5);
        QTRY_COMPARE(link->bridgeZoomSpeed(), 0.75);
        QCOMPARE(bridge->feel().turn, 2.5);
    }

    void theResponseCanBeReadAndSetFromTheKcm()
    {
        auto bridge = attachBridge();
        startDaemon();
        link->start();
        QTRY_VERIFY(link->bridgeAvailable());
        QCOMPARE(link->bridgeDeadZone(), 0.0);
        QCOMPARE(link->bridgeCurve(), 1.0);
        link->setBridgeDeadZone(14);
        link->setBridgeCurve(1.7);
        QTRY_COMPARE(link->bridgeDeadZone(), 14.0);
        QTRY_COMPARE(link->bridgeCurve(), 1.7);
        QCOMPARE(bridge->baseResponse().curve, 1.7);
    }

    void buttonBindingsAndCommandListsReachTheKcm()
    {
        auto bridge = attachBridge();
        startDaemon();
        link->start();
        QTRY_VERIFY(link->bridgeAvailable());
        QVERIFY(link->bridgeButtonBindings().isEmpty());
        QVERIFY(link->bridgeCommands().isEmpty());
        link->setBridgeButton(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 1, QStringLiteral("Part Studio"), QStringLiteral("fillet"));
        QTRY_VERIFY(!link->bridgeButtonBindings().isEmpty());
        const QVariantMap shown = link->bridgeButtonBindings().value(QStringLiteral("Onshape")).toMap().value(QStringLiteral("Part Studio")).toMap().value(QStringLiteral("1")).toMap();
        QCOMPARE(shown.value(QStringLiteral("id")).toString(), QStringLiteral("fillet"));
        QCOMPARE(bridge->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 1)->baseId, QStringLiteral("fillet"));
        link->clearBridgeButton(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 1);
        QTRY_VERIFY(link->bridgeButtonBindings().isEmpty());
    }

    void theKcmCanListAndApplySuggestedButtons()
    {
        auto bridge = attachBridge();
        startDaemon();
        link->start();
        QTRY_VERIFY(link->bridgeAvailable());
        QCOMPARE(link->bridgeSuggestedApps(), QStringList{QStringLiteral("Onshape")});
        link->useSuggestedButtons(QStringLiteral("Onshape")); // nothing to apply without its commands: harmless
        QTest::qWait(100);
        QVERIFY(bridge->buttonBindings().isEmpty());
    }

    // ---- button actions on the desktop, as the KCM sees them ----
    void theKcmReportsWhetherTheDaemonCanDoButtonActions()
    {
        startDaemon();
        link->start();
        QTRY_VERIFY(link->isRunning());
        QVERIFY(!link->actionsAvailable()); // this daemon has no action engine
        QVERIFY(link->buttonActions().isEmpty());
    }

    void theKcmSetsAndClearsKeyAndClickActions()
    {
        SilentSender sender;
        ActionEngine actions(core, &sender);
        actions.setSettingsPath(dir.filePath(QStringLiteral("actions.json")));
        dbus->setActionEngine(&actions);
        startDaemon();
        link->start();
        QTRY_VERIFY(link->actionsAvailable());

        QCOMPARE(link->setKeysAction(1, QStringLiteral("ctrl+shift+z"), false), QString()); // no problem
        QTRY_VERIFY(link->buttonActions().contains(QStringLiteral("1")));
        const QVariantMap a = link->buttonActions().value(QStringLiteral("1")).toMap();
        QCOMPARE(a.value(QStringLiteral("type")).toString(), QStringLiteral("keys"));
        QCOMPARE(a.value(QStringLiteral("keys")).toStringList(), (QStringList{QStringLiteral("ctrl"), QStringLiteral("shift"), QStringLiteral("z")}));
        QCOMPARE(actions.bindings().get(1)->keyText(), QStringLiteral("ctrl+shift+z"));

        QCOMPARE(link->setClickAction(0, QStringLiteral("middle"), true), QString());
        QTRY_VERIFY(link->buttonActions().contains(QStringLiteral("0")));
        QCOMPARE(link->buttonActions().value(QStringLiteral("0")).toMap().value(QStringLiteral("hold")).toBool(), true);

        link->clearButtonAction(1);
        QTRY_VERIFY(!link->buttonActions().contains(QStringLiteral("1")));
        QVERIFY(link->buttonActions().contains(QStringLiteral("0"))); // the other is untouched
        dbus->setActionEngine(nullptr);
    }

    void aBadKeyTextIsRefusedWithAReasonAndNothingIsSent()
    {
        SilentSender sender;
        ActionEngine actions(core, &sender);
        actions.setSettingsPath(dir.filePath(QStringLiteral("actions.json")));
        dbus->setActionEngine(&actions);
        startDaemon();
        link->start();
        QTRY_VERIFY(link->actionsAvailable());
        const QString why = link->setKeysAction(0, QStringLiteral("ctrl+banana"), false);
        QVERIFY(why.contains(QStringLiteral("banana")));
        QCOMPARE(link->keyTextProblem(QStringLiteral("ctrl+z")), QString());
        QVERIFY(!link->keyTextProblem(QStringLiteral("ctrl+")).isEmpty());
        QCOMPARE(link->setClickAction(0, QStringLiteral("side"), false).isEmpty(), false); // unknown mouse button
        QTest::qWait(150);
        QVERIFY(actions.bindings().isEmpty());
        dbus->setActionEngine(nullptr);
    }

    void theKcmSetsScrollRunAndMacroActionsAndSeesTheirText()
    {
        SilentSender sender;
        ActionEngine actions(core, &sender);
        actions.setSettingsPath(dir.filePath(QStringLiteral("actions.json")));
        dbus->setActionEngine(&actions);
        startDaemon();
        link->start();
        QTRY_VERIFY(link->actionsAvailable());

        QCOMPARE(link->setScrollAction(0, QStringLiteral("down"), 3, true), QString());
        QCOMPARE(link->setRunAction(1, QStringLiteral("notify-send \"two words\" body")), QString());
        QCOMPARE(link->setMacroAction(2, QStringLiteral("ctrl+a; wait 100; ctrl+c")), QString());
        QTRY_COMPARE(link->buttonActions().size(), 3);
        const QVariantMap sc = link->buttonActions().value(QStringLiteral("0")).toMap();
        QCOMPARE(sc.value(QStringLiteral("direction")).toString(), QStringLiteral("down"));
        QCOMPARE(sc.value(QStringLiteral("notches")).toInt(), 3);
        QCOMPARE(sc.value(QStringLiteral("hold")).toBool(), true);
        const QVariantMap run = link->buttonActions().value(QStringLiteral("1")).toMap();
        QCOMPARE(run.value(QStringLiteral("text")).toString(), QStringLiteral("notify-send \"two words\" body")); // ready to show and edit
        const QVariantMap mac = link->buttonActions().value(QStringLiteral("2")).toMap();
        QCOMPARE(mac.value(QStringLiteral("text")).toString(), QStringLiteral("ctrl+a; wait 100; ctrl+c"));
        QCOMPARE(link->buttonActions().value(QStringLiteral("0")).toMap().value(QStringLiteral("summary")).toString(), QStringLiteral("Hold Scroll down x3"));
        dbus->setActionEngine(nullptr);
    }

    void badScrollRunAndMacroInputIsRefusedWithAReason()
    {
        SilentSender sender;
        ActionEngine actions(core, &sender);
        actions.setSettingsPath(dir.filePath(QStringLiteral("actions.json")));
        dbus->setActionEngine(&actions);
        startDaemon();
        link->start();
        QTRY_VERIFY(link->actionsAvailable());
        QVERIFY(!link->setScrollAction(0, QStringLiteral("sideways"), 1, false).isEmpty());
        QVERIFY(!link->setScrollAction(0, QStringLiteral("up"), 0, false).isEmpty());
        QVERIFY(!link->setScrollAction(0, QStringLiteral("up"), 99, false).isEmpty());
        QVERIFY(link->setRunAction(0, QStringLiteral("foo \"bar")).contains(QStringLiteral("quote"), Qt::CaseInsensitive));
        QVERIFY(!link->setRunAction(0, QString()).isEmpty());
        QVERIFY(link->setMacroAction(0, QStringLiteral("ctrl+a; ctrl+banana")).contains(QStringLiteral("banana")));
        QVERIFY(!link->setMacroAction(0, QString()).isEmpty());
        QCOMPARE(link->commandTextProblem(QStringLiteral("ls -l")), QString());
        QVERIFY(!link->commandTextProblem(QString()).isEmpty());
        QCOMPARE(link->macroTextProblem(QStringLiteral("a; wait 10")), QString());
        QVERIFY(!link->macroTextProblem(QStringLiteral("wait")).isEmpty());
        QTest::qWait(150);
        QVERIFY(actions.bindings().isEmpty()); // nothing was sent
        dbus->setActionEngine(nullptr);
    }

    void withoutADaemonTheActionCallsAreHarmless()
    {
        link->start();
        QTest::qWait(100);
        QVERIFY(!link->actionsAvailable());
        link->setKeysAction(0, QStringLiteral("ctrl+z"), false);
        link->setClickAction(0, QStringLiteral("left"), false);
        link->clearButtonAction(0);
        QVERIFY(link->buttonActions().isEmpty());
    }

    void theBridgeStateIsForgottenWhenTheDaemonGoesAway()
    {
        auto bridge = attachBridge();
        startDaemon();
        link->start();
        QTRY_VERIFY(link->bridgeAvailable());
        link->setBridgeEnabled(true);
        QTRY_COMPARE(link->bridgeState(), QStringLiteral("listening"));
        QDBusConnection::sessionBus().unregisterService(service);
        QTRY_VERIFY(!link->isRunning());
        QVERIFY(!link->bridgeAvailable());
        QCOMPARE(link->bridgeState(), QStringLiteral("unavailable"));
        QVERIFY(link->bridgeUrl().isEmpty());
        QVERIFY(!link->bridgeEnabled());
    }

    void suspendingWithoutADaemonAnswersFalseAsynchronously()
    {
        link->start();
        bool called = false, result = true;
        link->suspendProfiles(true, [&](bool ok) { called = true; result = ok; });
        QVERIFY(!called); // never re-enter the caller before returning
        QTRY_VERIFY(called);
        QVERIFY(!result);
    }

    void suspendingAndResumingReachesTheDaemon()
    {
        startDaemon();
        link->start();
        QTRY_VERIFY(link->isRunning());
        bool ok = false;
        link->suspendProfiles(true, [&](bool r) { ok = r; });
        QTRY_VERIFY(ok);
        QVERIFY(applier->isSuspended());
        ok = false;
        link->suspendProfiles(false, [&](bool r) { ok = r; });
        QTRY_VERIFY(ok);
        QVERIFY(!applier->isSuspended());
    }
};

QTEST_GUILESS_MAIN(TstDaemonLink)
#include "tst_daemonlink.moc"
