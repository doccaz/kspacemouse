// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// The radial menu's runtime against the fake spacenavd: opening mutes every other client and starts reading the raw
// puck, the puck picks a slice, and however it ends the user's sensitivity comes back.
#include "daemoncore.h"
#include "fakespnavserver.h"
#include "profileapplier.h"
#include "profileengine.h"
#include "radialmenu.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Spnav;

class TstRadialMenu : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    QTemporaryDir dir;
    DaemonCore *core = nullptr;
    ProfileEngine *engine = nullptr;
    ProfileApplier *applier = nullptr;
    RadialMenu *menu = nullptr;

    // Push the puck at \a degrees clockwise from North on the screen (North = pushed away from you), \a fraction of full travel.
    void push(double degrees, double fraction)
    {
        const double a = degrees * M_PI / 180.0;
        const int right = int(std::lround(360 * fraction * std::sin(a)));
        const int away = int(std::lround(400 * fraction * std::cos(a)));
        server.sendRawAxis(0, right);
        server.sendRawAxis(2, away); // measured on a real device: pushing away is positive on raw axis 2
    }
    int axisRequests() const
    {
        int n = 0;
        for (const auto &r : server.requests) n += r.req == quint32(SetEvMask) && (r.data[0] & 0x10);
        return n;
    }

private Q_SLOTS:
    void init()
    {
        QVERIFY(server.listen());
        server.config = {};
        server.config.sens = 1.25f;
        server.config.nButtons = 2;
        server.useConfigModel();
        server.setStringReply(DevName, "SpaceMouse Test");
        server.requests.clear();
        core = new DaemonCore(this);
        core->setSocketPath(server.path());
        core->setReconnectInterval(50);
        engine = new ProfileEngine(this);
        engine->setStorePath(dir.filePath(QStringLiteral("profiles.json")));
        applier = new ProfileApplier(core, engine, this);
        applier->setMarkerPath(dir.filePath(QStringLiteral("muted.json")));
        QFile::remove(dir.filePath(QStringLiteral("muted.json")));
        menu = new RadialMenu(core, applier, this);
        core->start();
        QTRY_VERIFY(core->isConnected());
        QTRY_VERIFY(core->hasDevice());
        QTRY_VERIFY(applier->isIdle());
    }
    void cleanup() { delete menu; delete applier; delete engine; delete core; server.stopListening(); }

    void openingSilencesEveryoneElseAndStartsReadingTheRawPuck()
    {
        QSignalSpy opened(menu, &RadialMenu::opened);
        menu->open();
        QVERIFY(menu->isOpen());
        QCOMPARE(opened.count(), 1);
        QTRY_COMPARE(server.config.sens, 0.0f);
        QTRY_VERIFY(axisRequests() >= 1);
    }

    void closingPutsEverythingBack()
    {
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        QSignalSpy closed(menu, &RadialMenu::closed);
        server.requests.clear();
        menu->close();
        QVERIFY(!menu->isOpen());
        QCOMPARE(closed.count(), 1);
        QTRY_COMPARE(server.config.sens, 1.25f);
        QTRY_VERIFY(!server.requests.empty());
        bool off = false;
        for (const auto &r : server.requests) if (r.req == quint32(SetEvMask) && !(r.data[0] & 0x10)) off = true;
        QVERIFY(off);
        menu->close(); // harmless twice
        QCOMPARE(closed.count(), 1);
    }

    void thePuckHighlightsSlicesClockwiseFromNorth()
    {
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        QSignalSpy active(menu, &RadialMenu::activeChanged);
        push(0, 0.5);
        QTRY_COMPARE(menu->active(), 0);
        push(90, 0.5);
        QTRY_COMPARE(menu->active(), 2);
        push(225, 0.5);
        QTRY_COMPARE(menu->active(), 5);
        QCOMPARE(active.last().at(0).toInt(), 5);
        push(0, 0.05); // back to the middle
        QTRY_COMPARE(menu->active(), -1);
    }

    void aFlickPicksTheSliceAndClosesTheMenu()
    {
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        QSignalSpy picked(menu, &RadialMenu::picked);
        push(180, 0.5);
        QTRY_COMPARE(menu->active(), 4);
        push(180, 1.0);
        QTRY_COMPARE(picked.count(), 1);
        QCOMPARE(picked.at(0).at(0).toInt(), 4);
        QVERIFY(!menu->isOpen());
        QTRY_COMPARE(server.config.sens, 1.25f);
    }

    void aHardPushOfTheRealDeviceReadsAsFullDeflection()
    {
        // measured on a SpaceMouse Wireless: a firm push reads about 360 raw sideways and 400 away/toward ("all the way")
        menu->setFlick(false); // so the menu stays open at the rim
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        QSignalSpy moved(menu, &RadialMenu::pointerMoved);
        server.sendRawAxis(2, 400);
        QTRY_VERIFY(!moved.isEmpty());
        QCOMPARE(moved.last().at(1).toDouble(), 1.0);
        server.sendRawAxis(2, 0);
        server.sendRawAxis(0, -180);
        QTRY_COMPARE(moved.last().at(0).toDouble(), -0.5);
    }

    void aPushPastFullStaysOnTheDiscInTheSameDirection()
    {
        menu->setFlick(false);
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        QSignalSpy moved(menu, &RadialMenu::pointerMoved);
        server.sendRawAxis(2, 600);
        QTRY_VERIFY(!moved.isEmpty());
        QCOMPARE(moved.last().at(1).toDouble(), 1.0); // not 1.33
        server.sendRawAxis(0, 720); // 2.0 sideways; y is 600/400 = 1.5, so clamp before comparing
        server.sendRawAxis(2, 800); // 2.0 away: now equal
        QTRY_VERIFY(moved.size() >= 3);
        const double x = moved.last().at(0).toDouble(), y = moved.last().at(1).toDouble();
        QVERIFY(qAbs(std::hypot(x, y) - 1.0) < 1e-9);
        QVERIFY(qAbs(x - y) < 1e-9); // equal pushes: 45 degrees
        server.sendRawAxis(0, 0); // back inside the disc: no scaling
        server.sendRawAxis(2, 100);
        QTRY_COMPARE(moved.last().at(1).toDouble(), 100.0 / 400.0);
        QCOMPARE(moved.last().at(0).toDouble(), 0.0);
    }

    void withFlickOffTheRimPicksNothing()
    {
        menu->setFlick(false);
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        QSignalSpy picked(menu, &RadialMenu::picked);
        push(180, 0.5);
        QTRY_COMPARE(menu->active(), 4);
        push(180, 1.0);
        QTest::qWait(100);
        QCOMPARE(picked.count(), 0);
        QVERIFY(menu->isOpen());
        menu->toggle(); // a tap still picks
        QCOMPARE(picked.count(), 1);
    }

    void theSecondTapPicksTheHighlightedSliceOrCancels()
    {
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        QSignalSpy picked(menu, &RadialMenu::picked);
        QSignalSpy cancelled(menu, &RadialMenu::cancelled);
        push(90, 0.5);
        QTRY_COMPARE(menu->active(), 2);
        menu->toggle(); // a tap while a slice is lit picks it
        QCOMPARE(picked.count(), 1);
        QCOMPARE(picked.at(0).at(0).toInt(), 2);
        QVERIFY(!menu->isOpen());
        QTRY_COMPARE(server.config.sens, 1.25f);

        menu->toggle(); // closed: opens
        QVERIFY(menu->isOpen());
        QTRY_COMPARE(server.config.sens, 0.0f);
        menu->toggle(); // nothing lit: cancels
        QCOMPARE(picked.count(), 1);
        QCOMPARE(cancelled.count(), 1);
        QVERIFY(!menu->isOpen());
        QTRY_COMPARE(server.config.sens, 1.25f);
    }

    void eventsWhileClosedAreIgnored()
    {
        QSignalSpy picked(menu, &RadialMenu::picked);
        push(0, 1.0);
        QTest::qWait(60);
        QCOMPARE(picked.count(), 0);
        QCOMPARE(menu->active(), -1);
    }

    void aFreshMenuStartsWithNothingLitEvenIfTheLastOneEndedLit()
    {
        menu->open();
        push(90, 0.5);
        QTRY_COMPARE(menu->active(), 2);
        menu->close();
        menu->open();
        QCOMPARE(menu->active(), -1);
        QTRY_COMPARE(server.config.sens, 0.0f);
        push(90, 0.5);
        QTRY_COMPARE(menu->active(), 2); // and it can pick afresh
    }

    void activeChangedSpeaksOnlyWhenTheSliceChanges()
    {
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        QSignalSpy active(menu, &RadialMenu::activeChanged);
        QSignalSpy moved(menu, &RadialMenu::pointerMoved);
        push(90, 0.5);
        push(95, 0.5);
        push(100, 0.5);
        QTRY_VERIFY(moved.count() >= 6);
        QCOMPARE(active.count(), 1); // the pointer moved many times, the slice once
    }

    void aNewMenuDoesNotInheritTheLastOnesPuckPosition()
    {
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        server.sendRawAxis(2, 175); // pushed away: North
        QTRY_COMPARE(menu->active(), 0);
        menu->close();
        QTRY_COMPARE(server.config.sens, 1.25f);
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        server.sendRawAxis(0, 175); // only the right axis moves: East, not North-East
        QTRY_COMPARE(menu->active(), 2);
    }

    void theWatchdogClosesAMenuNobodyFinishedAndTheSensitivityComesBack()
    {
        menu->setTimeout(150);
        QSignalSpy cancelled(menu, &RadialMenu::cancelled);
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        QTRY_COMPARE_WITH_TIMEOUT(cancelled.count(), 1, 3000);
        QVERIFY(!menu->isOpen());
        QTRY_COMPARE(server.config.sens, 1.25f);
    }

    void losingTheDaemonConnectionClosesTheMenu()
    {
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        QSignalSpy cancelled(menu, &RadialMenu::cancelled);
        server.dropClient();
        QTRY_COMPARE(cancelled.count(), 1);
        QVERIFY(!menu->isOpen());
    }

    void theAxesAreConfigurable()
    {
        RadialMenu::Axes a;
        a.xAxis = 3; a.xSign = -1; // tilt, mirrored
        a.yAxis = 5; a.ySign = 1;
        menu->setAxes(a);
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        server.sendRawAxis(3, -175); // x: -(-175) -> right
        server.sendRawAxis(5, 0);
        QTRY_COMPARE(menu->active(), 2);
        server.sendRawAxis(3, 0);
        server.sendRawAxis(5, 175); // y up -> North
        QTRY_COMPARE(menu->active(), 0);
    }

    void fourSlotsAreSupported()
    {
        Radial::Config c;
        c.slots = 4;
        menu->setConfig(c);
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        push(30, 0.5); // 8 slots would say NE; 4 says North
        QTRY_COMPARE(menu->active(), 0);
        push(60, 0.5);
        QTRY_COMPARE(menu->active(), 1);
    }

    void aMenuOpenedWhileOpenIsIgnored()
    {
        QSignalSpy opened(menu, &RadialMenu::opened);
        menu->open();
        menu->open();
        QCOMPARE(opened.count(), 1);
    }
};

QTEST_GUILESS_MAIN(TstRadialMenu)
#include "tst_radialmenu.moc"
