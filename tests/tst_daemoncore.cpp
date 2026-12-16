// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "daemoncore.h"
#include "fakespnavserver.h"

#include <QSignalSpy>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Spnav;

class TstDaemonCore : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    DaemonCore *core = nullptr;

private Q_SLOTS:
    void init()
    {
        QVERIFY(server.listen());
        server.protocolVersion = 1;
        server.config = {};
        server.config.nAxes = 6;
        server.config.nButtons = 15;
        server.useConfigModel();
        server.setStringReply(DevName, "SpaceMouse Test");
        server.setStringReply(DevPath, "/dev/input/event31");
        core = new DaemonCore(this);
        core->setSocketPath(server.path());
        core->setReconnectInterval(50);
    }
    void cleanup() { delete core; core = nullptr; server.stopListening(); }

    void connectsAndReadsDeviceInfo()
    {
        QSignalSpy spy(core, &DaemonCore::deviceInfoChanged);
        core->start();
        QTRY_VERIFY(core->isConnected());
        QTRY_VERIFY(core->hasDevice());
        QCOMPARE(core->deviceName(), QStringLiteral("SpaceMouse Test"));
        QCOMPARE(core->numAxes(), 6);
        QCOMPARE(core->numButtons(), 15);
        QTRY_COMPARE(core->devicePath(), QStringLiteral("/dev/input/event31"));
        QVERIFY(spy.count() >= 1);
    }

    void readsTheUsbIdAndTheKernelsHidVersion()
    {
        QTemporaryDir sys;
        QVERIFY(QDir().mkpath(sys.filePath(QStringLiteral("event31/device/id"))));
        QFile v(sys.filePath(QStringLiteral("event31/device/id/version")));
        QVERIFY(v.open(QIODevice::WriteOnly));
        v.write("0111\n");
        v.close();
        server.config.usbVendor = 0x256f;
        server.config.usbProduct = 0xc63a;
        core->setSysInputRoot(sys.path());
        core->start();
        QTRY_VERIFY(core->hasDevice());
        QCOMPARE(core->usbVendor(), 0x256f);
        QCOMPARE(core->usbProduct(), 0xc63a);
        QCOMPARE(core->hidVersion(), QStringLiteral("0111"));
        // unplugged: nothing stale is left
        server.config.failReq = DevName;
        core->reconnect();
        QTRY_VERIFY(!core->hasDevice());
        QCOMPARE(core->usbVendor(), 0);
        QCOMPARE(core->hidVersion(), QString());
    }

    void aDeviceWithoutAUsbIdOrSysfsEntryStillWorks()
    {
        QTemporaryDir sys; // no event31 inside
        core->setSysInputRoot(sys.path());
        core->start();
        QTRY_VERIFY(core->hasDevice());
        QCOMPARE(core->usbVendor(), 0);
        QCOMPARE(core->usbProduct(), 0);
        QCOMPARE(core->hidVersion(), QString());
    }

    void missingDevicePathDoesNotHideTheDevice()
    {
        // Serial or non-evdev devices may have no path; the device is still usable.
        server.setStringReply(DevPath, "");
        server.config.failReq = DevPath;
        core->start();
        QTRY_VERIFY(core->hasDevice());
        QCOMPARE(core->devicePath(), QString());
    }

    void reportsNoDeviceWhenDaemonHasNone()
    {
        server.config.failReq = DevName; // spacenavd answers -1 when nothing is plugged in
        core->start();
        QTRY_VERIFY(core->isConnected());
        QTest::qWait(200);
        QVERIFY(!core->hasDevice());
        QCOMPARE(core->deviceName(), QString());
    }

    void asksAgainWhenTheFirstDeviceNameRequestFails()
    {
        // The panel showed "No 3D mouse is connected" for a mouse that was there, and never recovered.
        server.config.failReq = DevName;
        core->start();
        QTRY_VERIFY(core->isConnected());
        QTest::qWait(100);
        QVERIFY(!core->hasDevice());
        server.config.failReq = 0;
        QTRY_VERIFY_WITH_TIMEOUT(core->hasDevice(), 2000);
        QCOMPARE(core->deviceName(), QStringLiteral("SpaceMouse Test"));
    }

    void connectsWhenDaemonStartsLater()
    {
        server.stopListening();
        core->start();
        QTest::qWait(200);
        QVERIFY(!core->isConnected());
        QVERIFY(server.listen());
        QTRY_VERIFY_WITH_TIMEOUT(core->isConnected(), 3000);
    }

    void reconnectsAfterDaemonRestart()
    {
        core->start();
        QTRY_VERIFY(core->hasDevice());
        QSignalSpy changed(core, &DaemonCore::connectedChanged);
        server.stopListening();
        QTRY_VERIFY(!core->isConnected());
        QVERIFY(!core->hasDevice()); // stale device info must not survive a disconnect
        QVERIFY(server.listen());
        QTRY_VERIFY_WITH_TIMEOUT(core->isConnected(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(core->hasDevice(), 3000);
        QCOMPARE(changed.count(), 2);
        QCOMPARE(changed.at(0).at(0).toBool(), false);
        QCOMPARE(changed.at(1).at(0).toBool(), true);
    }

    void hotplugRefreshesDeviceInfo()
    {
        server.config.failReq = DevName;
        core->start();
        QTRY_VERIFY(core->isConnected());
        QTest::qWait(150);
        QVERIFY(!core->hasDevice());
        server.config.failReq = 0;
        server.sendDevice(0, 1, 0x20a, 0x256f, 0xc62e);
        QTRY_VERIFY(core->hasDevice());
        QCOMPARE(core->deviceName(), QStringLiteral("SpaceMouse Test"));
    }

    void deviceRemovalClearsInfo()
    {
        core->start();
        QTRY_VERIFY(core->hasDevice());
        server.config.failReq = DevName;
        server.sendDevice(1, 1, 0x20a, 0x256f, 0xc62e);
        QTRY_VERIFY(!core->hasDevice());
    }

    void pauseGatesInputEventsButNotConnection()
    {
        core->start();
        QTRY_VERIFY(core->isConnected());
        QSignalSpy motion(core, &DaemonCore::motion);
        QSignalSpy button(core, &DaemonCore::button);
        QSignalSpy rawButton(core, &DaemonCore::rawButton);
        QSignalSpy paused(core, &DaemonCore::pausedChanged);
        core->setPaused(true);
        QCOMPARE(paused.count(), 1);
        core->setPaused(true); // no change => no signal
        QCOMPARE(paused.count(), 1);
        server.sendMotion(1, 2, 3, 4, 5, 6);
        server.sendButton(0, true);
        server.sendRawButton(0, true);
        QTest::qWait(150);
        QCOMPARE(motion.count(), 0);
        QCOMPARE(button.count(), 0);
        QCOMPARE(rawButton.count(), 0);
        QVERIFY(core->isConnected());
        core->setPaused(false);
        server.sendMotion(1, 2, 3, 4, 5, 6);
        server.sendButton(0, true);
        server.sendRawButton(0, true);
        QTRY_COMPARE(motion.count(), 1);
        QTRY_COMPARE(button.count(), 1);
        QTRY_COMPARE(rawButton.count(), 1);
    }

    void stopDisconnectsAndStopsRetrying()
    {
        core->start();
        QTRY_VERIFY(core->isConnected());
        core->stop();
        QVERIFY(!core->isConnected());
        QTest::qWait(250);
        QVERIFY(!core->isConnected()); // no reconnect after an explicit stop
    }

    void startIsIdempotent()
    {
        core->start();
        core->start();
        QTRY_VERIFY(core->isConnected());
        QSignalSpy spy(core, &DaemonCore::connectedChanged);
        QTest::qWait(200);
        QCOMPARE(spy.count(), 0);
    }
};

QTEST_GUILESS_MAIN(TstDaemonCore)
#include "tst_daemoncore.moc"
