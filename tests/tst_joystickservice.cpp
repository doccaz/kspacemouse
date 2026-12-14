// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// The puck feeding the virtual joystick, with a fake sender (the real uinput device is tested in tst_joysticksender).
#include "actionengine.h"
#include "daemoncore.h"
#include "fakejoystick.h"
#include "fakespnavserver.h"
#include "joystickservice.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <linux/input-event-codes.h>

using namespace Spnav;
using Axes = Joystick::Axes;

namespace {
struct NullSender : InputSender {
    bool available() override { return true; }
    QString error() const override { return {}; }
    QList<std::pair<int, bool>> events;
    void press(int code) override { events.append({code, true}); }
    void release(int code) override { events.append({code, false}); }
};
} // namespace

class TstJoystickService : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    DaemonCore *core = nullptr;
    FakeJoystick joy;
    JoystickService *svc = nullptr;

    void motion(int x, int y, int z, int rx, int ry, int rz) { Q_EMIT core->motion(x, y, z, rx, ry, rz, 16); }
    void press(int b) { Q_EMIT core->rawButton(b, true); }
    void release(int b) { Q_EMIT core->rawButton(b, false); }
    int resets() const
    {
        int n = 0;
        for (const auto &c : joy.calls) n += c.kind == FakeJoystick::Call::Reset;
        return n;
    }
    void connectCore()
    {
        core->start();
        QTRY_VERIFY(core->isConnected());
        QTRY_VERIFY(core->hasDevice());
    }

private Q_SLOTS:
    void init()
    {
        QVERIFY(server.listen());
        server.config = {};
        server.config.nAxes = 6;
        server.config.nButtons = 15;
        server.useConfigModel();
        server.setStringReply(DevName, "SpaceMouse Test");
        core = new DaemonCore(this);
        core->setSocketPath(server.path());
        core->setReconnectInterval(50);
        joy = FakeJoystick();
        svc = new JoystickService(core, &joy, this);
    }
    void cleanup()
    {
        delete svc;
        svc = nullptr;
        delete core;
        core = nullptr;
        server.stopListening();
    }

    void itIsOffUntilEnabled()
    {
        QVERIFY(!svc->enabled());
        motion(100, 0, 0, 0, 0, 0);
        press(0);
        release(0);
        QVERIFY(joy.calls.isEmpty());
        QCOMPARE(joy.availableCalls, 0); // no device made for someone who never turns it on
        QVERIFY(!svc->ownsButton(0));
    }

    void enablingMakesTheDeviceAtOnce()
    {
        svc->setEnabled(true);
        QCOMPARE(joy.availableCalls, 1);
        QVERIFY(svc->enabled());
        QVERIFY(svc->error().isEmpty());
        QVERIFY(joy.calls.isEmpty()); // at rest, nothing is sent
    }

    void motionGoesThroughTheMapper()
    {
        svc->setEnabled(true);
        motion(10, -20, 30, -40, 50, -60);
        QCOMPARE(joy.axes, (Axes{10, -20, 30, -40, 50, -60}));
        motion(0, 0, 0, 0, 0, 0);
        QCOMPARE(joy.axes, Axes{});
    }

    void theMappingIsApplied()
    {
        Joystick::Config c;
        c.axes[0].invert = true;
        c.axes[1].source = 2;
        c.axes[2].deadZone = 0.5;
        svc->setEnabled(true);
        svc->setMapping(c);
        motion(100, 7, 90, 0, 0, 0);
        QCOMPARE(joy.axes, (Axes{-100, 90, 0, 0, 0, 0}));
    }

    void aNewMappingMovesTheStickUnderAHeldPuck()
    {
        svc->setEnabled(true);
        motion(100, 0, 0, 0, 0, 0);
        QCOMPARE(joy.axes[0], 100);
        Joystick::Config c;
        c.axes[0].invert = true;
        svc->setMapping(c);
        QCOMPARE(joy.axes[0], -100);
    }

    void theMappingIsSanitised()
    {
        Joystick::Config c;
        c.axes[0].deadZone = 5;
        c.axes[1].source = 99;
        svc->setMapping(c);
        QCOMPARE(svc->mapping().axes[0].deadZone, 0.9);
        QCOMPARE(svc->mapping().axes[1].source, -1);
    }

    void motionOverTheWireReachesTheJoystick()
    {
        svc->setEnabled(true);
        connectCore();
        server.sendMotion(120, 0, -80, 0, 0, 0);
        QTRY_COMPARE(joy.axes, (Axes{120, 0, -80, 0, 0, 0}));
    }

    void buttonsAreJoystickButtonsByDefault()
    {
        svc->setEnabled(true);
        press(3);
        QCOMPARE(joy.held, QList<int>{3});
        release(3);
        QVERIFY(joy.held.isEmpty());
        QCOMPARE(joy.calls.size(), 2);
    }

    void aButtonOutsideTheMapIsLeftAlone()
    {
        svc->setEnabled(true);
        svc->setButtonMap({{0, 5}});
        QVERIFY(svc->ownsButton(0));
        QVERIFY(!svc->ownsButton(1));
        press(1);
        QVERIFY(joy.calls.isEmpty());
        press(0);
        QCOMPARE(joy.held, QList<int>{5});
    }

    void ownsButtonOnlyWhileEnabled()
    {
        QVERIFY(!svc->ownsButton(0));
        svc->setEnabled(true);
        QVERIFY(svc->ownsButton(0));
        svc->setEnabled(false);
        QVERIFY(!svc->ownsButton(0));
    }

    void aButtonMapIsSanitised()
    {
        svc->setButtonMap({{0, 40}, {1, -1}, {-2, 3}, {4, 31}});
        QCOMPARE(svc->buttonMap(), (QHash<int, int>{{4, 31}}));
    }

    void aReleaseAlwaysGoesThrough()
    {
        svc->setEnabled(true);
        press(2);
        svc->setButtonMap({}); // nothing is a joystick button now; the held one was let go
        QVERIFY(joy.held.isEmpty());
        release(2); // nothing more happens
        QCOMPARE(joy.calls.size(), 2);
    }

    void changingTheMapReleasesWhatIsHeld()
    {
        svc->setEnabled(true);
        press(2);
        QCOMPARE(joy.held, QList<int>{2});
        svc->setButtonMap({{2, 9}});
        QVERIFY(joy.held.isEmpty());
        release(2);
        press(2);
        QCOMPARE(joy.held, QList<int>{9});
    }

    void aSameMapChangesNothing()
    {
        svc->setEnabled(true);
        press(2);
        svc->setButtonMap(svc->buttonMap());
        QCOMPARE(joy.held, QList<int>{2});
    }

    void twoButtonsOnOneJoystickButtonKeepItDownUntilBothLetGo()
    {
        svc->setEnabled(true);
        svc->setButtonMap({{0, 4}, {1, 4}});
        press(0);
        press(1);
        release(0);
        QCOMPARE(joy.held, QList<int>{4});
        release(1);
        QVERIFY(joy.held.isEmpty());
    }

    void aDuplicatePressIsOneDown()
    {
        svc->setEnabled(true);
        press(0);
        press(0);
        QCOMPARE(joy.calls.size(), 1);
    }

    void disablingLetsEverythingGo()
    {
        svc->setEnabled(true);
        motion(100, 100, 0, 0, 0, 0);
        press(1);
        svc->setEnabled(false);
        QCOMPARE(joy.axes, Axes{});
        QVERIFY(joy.held.isEmpty());
        QCOMPARE(resets(), 1);
        motion(50, 0, 0, 0, 0, 0); // ignored now
        QCOMPARE(joy.axes, Axes{});
    }

    void aPuckHeldThroughADisableDoesNotComeBackOnEnable()
    {
        svc->setEnabled(true);
        motion(100, 0, 0, 0, 0, 0);
        svc->setEnabled(false);
        svc->setEnabled(true);
        QCOMPARE(joy.axes, Axes{}); // nothing replayed: the next event decides
    }

    void pausingLetsEverythingGo()
    {
        svc->setEnabled(true);
        connectCore();
        motion(100, 0, 0, 0, 0, 0);
        press(0);
        core->setPaused(true);
        QCOMPARE(joy.axes, Axes{});
        QVERIFY(joy.held.isEmpty());
        core->setPaused(false);
        server.sendMotion(30, 0, 0, 0, 0, 0);
        QTRY_COMPARE(joy.axes[0], 30);
    }

    void pausedEventsDoNotArrive()
    {
        svc->setEnabled(true);
        connectCore();
        core->setPaused(true);
        server.sendMotion(200, 0, 0, 0, 0, 0);
        server.sendRawButton(0, true);
        QTest::qWait(100);
        QCOMPARE(joy.axes, Axes{});
        QVERIFY(joy.held.isEmpty());
    }

    void aPuckHeldBeforeAPauseIsForgotten()
    {
        svc->setEnabled(true);
        connectCore();
        motion(100, 0, 0, 0, 0, 0);
        core->setPaused(true);
        core->setPaused(false);
        Joystick::Config c;
        c.axes[0].invert = true;
        svc->setMapping(c); // would move the stick if the old reading were still remembered
        QCOMPARE(joy.axes, Axes{});
    }

    void aButtonHeldBeforeAPauseCanBePressedAgain()
    {
        svc->setEnabled(true);
        connectCore();
        press(0);
        core->setPaused(true);
        core->setPaused(false);
        const int before = joy.calls.size();
        release(0); // the old press is forgotten: nothing to release
        QCOMPARE(joy.calls.size(), before);
        press(0);
        QCOMPARE(joy.held, QList<int>{0});
    }

    void theConnectionGoingDownLetsEverythingGo()
    {
        svc->setEnabled(true);
        motion(100, 0, 0, 0, 0, 0);
        press(1);
        Q_EMIT core->connectedChanged(false);
        QCOMPARE(joy.axes, Axes{});
        QVERIFY(joy.held.isEmpty());
    }

    void changingTheErrorIsAnnouncedOnce()
    {
        svc->setEnabled(true);
        QSignalSpy spy(svc, &JoystickService::changed);
        joy.ok = false;
        motion(1, 0, 0, 0, 0, 0);
        QCOMPARE(spy.count(), 1);
        motion(2, 0, 0, 0, 0, 0); // same error: nothing new to announce
        QCOMPARE(spy.count(), 1);
        joy.ok = true;
        motion(3, 0, 0, 0, 0, 0);
        QCOMPARE(spy.count(), 2);
    }

    void spacenavdDroppingLetsEverythingGo()
    {
        svc->setEnabled(true);
        connectCore();
        server.sendMotion(100, 0, 0, 0, 0, 0);
        QTRY_COMPARE(joy.axes[0], 100);
        press(2);
        server.stopListening();
        QTRY_VERIFY(!core->isConnected());
        QCOMPARE(joy.axes, Axes{});
        QVERIFY(joy.held.isEmpty());
    }

    void theDeviceGoingAwayLetsEverythingGo()
    {
        svc->setEnabled(true);
        connectCore();
        server.sendMotion(100, 0, 0, 0, 0, 0);
        QTRY_COMPARE(joy.axes[0], 100);
        press(2);
        server.config.failReq = DevName; // the refresh that follows finds no device
        server.sendDevice(1, 1, 0x20a, 0x256f, 0xc62e);
        QTRY_VERIFY(!core->hasDevice());
        QCOMPARE(joy.axes, Axes{});
        QVERIFY(joy.held.isEmpty());
    }

    void destroyingItLetsEverythingGo()
    {
        svc->setEnabled(true);
        motion(100, 0, 0, 0, 0, 0);
        press(0);
        delete svc;
        svc = nullptr;
        QCOMPARE(joy.axes, Axes{});
        QVERIFY(joy.held.isEmpty());
    }

    void aJoystickThatCannotBeMadeIsReportedNotUsed()
    {
        joy.ok = false;
        QSignalSpy spy(svc, &JoystickService::changed);
        svc->setEnabled(true);
        QCOMPARE(svc->error(), joy.why);
        QVERIFY(spy.count() >= 1);
        motion(100, 0, 0, 0, 0, 0);
        press(0);
        QVERIFY(joy.calls.isEmpty());
        QVERIFY(joy.held.isEmpty());
    }

    void theErrorClearsWhenTheJoystickWorksAgain()
    {
        joy.ok = false;
        svc->setEnabled(true);
        QVERIFY(!svc->error().isEmpty());
        joy.ok = true;
        motion(10, 0, 0, 0, 0, 0);
        QVERIFY(svc->error().isEmpty());
        QCOMPARE(joy.axes[0], 10);
    }

    void theActionEngineLeavesJoystickButtonsAlone()
    {
        QTemporaryDir dir;
        NullSender input;
        ActionEngine engine(core, &input);
        engine.setSettingsPath(dir.filePath(QStringLiteral("actions.json")));
        engine.setJoystickOwnsButton([this](int b) { return svc->ownsButton(b); });
        connectCore();
        QTRY_VERIFY(engine.ready());
        Action a;
        a.type = Action::Keys;
        a.keys = {KEY_A};
        QVERIFY(engine.setAction(0, a));
        QVERIFY(engine.setAction(1, a));
        svc->setButtonMap({{0, 0}}); // button 0 is a joystick button, button 1 keeps its action
        svc->setEnabled(true);
        press(0);
        release(0);
        QVERIFY(input.events.isEmpty());
        press(1);
        release(1);
        QCOMPARE(input.events.size(), 2);
        svc->setEnabled(false); // the mode is off: the action works again
        input.events.clear();
        press(0);
        release(0);
        QCOMPARE(input.events.size(), 2);
    }
};

QTEST_GUILESS_MAIN(TstJoystickService)
#include "tst_joystickservice.moc"
