// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// SaveCoordinator: what the KCM's Apply does. Profiles are written to their file; the device settings
// are saved by spacenavd with profiles suspended, so a profile's values never end up in its config file.
#include "daemoncore.h"
#include "daemondbus.h"
#include "daemonlink.h"
#include "fakespnavserver.h"
#include "profileapplier.h"
#include "profileengine.h"
#include "profilesmodel.h"
#include "profilestore.h"
#include "savecoordinator.h"
#include "settingsmodel.h"

#include <QDBusConnection>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Spnav;

class TstSaveCoordinator : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    QTemporaryDir dir;
    DaemonCore *core = nullptr;
    ProfileEngine *engine = nullptr;
    ProfileApplier *applier = nullptr;
    DaemonDBus *dbus = nullptr;
    DaemonLink *link = nullptr;
    SettingsModel *settings = nullptr;
    ProfilesModel *profiles = nullptr;
    SaveCoordinator *coord = nullptr;
    QString service;
    bool daemonUp = false;
    float sensWhenSaved = -1;
    bool suspendedWhenSaved = false;

    void startDaemon()
    {
        QVERIFY(dbus->registerOn(QDBusConnection::sessionBus(), service));
        daemonUp = true;
        link->start();
        QTRY_VERIFY(link->isRunning());
    }
    static Profile profile(const QString &id, const QString &app, double sens)
    {
        Profile p;
        p.id = id; p.name = id; p.appIds = {app};
        p.motion.sensitivity = sens;
        return p;
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (!QDBusConnection::sessionBus().isConnected()) QSKIP("no session bus (run via dbus-run-session)");
        service = QStringLiteral("org.kde.kspacemouse.savetest%1").arg(QCoreApplication::applicationPid());
    }
    void init()
    {
        daemonUp = false;
        sensWhenSaved = -1;
        suspendedWhenSaved = false;
        QVERIFY(server.listen());
        server.config = {};
        server.config.nButtons = 2;
        server.useConfigModel();
        server.setStringReply(DevName, "SpaceMouse Test");
        // Record what spacenavd would persist: the live sensitivity at the moment of the save request.
        auto inner = server.handler;
        server.handler = [this, inner](const FakeSpnavServer::Request &r) {
            if (r.req == CfgSave) { sensWhenSaved = server.config.sens; suspendedWhenSaved = applier && applier->isSuspended(); }
            return inner(r);
        };
        core = new DaemonCore(this);
        core->setSocketPath(server.path());
        core->setReconnectInterval(50);
        engine = new ProfileEngine(this);
        engine->setStorePath(dir.filePath(QStringLiteral("p.json")));
        QFile::remove(dir.filePath(QStringLiteral("p.json")));
        applier = new ProfileApplier(core, engine, this);
        dbus = new DaemonDBus(core, this);
        dbus->setProfileEngine(engine);
        dbus->setProfileApplier(applier);
        link = new DaemonLink(this);
        link->setService(service);
        settings = new SettingsModel(core, this);
        profiles = new ProfilesModel(this);
        profiles->setStorePath(dir.filePath(QStringLiteral("p.json")));
        coord = new SaveCoordinator(settings, profiles, link, this);
        core->start();
        QTRY_VERIFY(settings->isLoaded());
    }
    void cleanup()
    {
        delete coord; delete profiles; delete settings; delete link; delete dbus; delete applier; delete engine; delete core;
        coord = nullptr;
        QDBusConnection::sessionBus().unregisterService(service);
        server.stopListening();
    }

    void nothingToSaveFinishesAtOnceAndTouchesNothing()
    {
        QVERIFY(!coord->needsSave());
        server.requests.clear();
        QSignalSpy done(coord, &SaveCoordinator::done);
        coord->save();
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(done.at(0).at(0).toBool());
        for (const auto &r : server.requests) QVERIFY(r.req != CfgSave);
    }

    void pressingApplyWithNoChangesDoesNotDisturbALiveProfile()
    {
        startDaemon();
        ProfileSet set;
        set.profiles = {profile(QStringLiteral("p"), QStringLiteral("app"), 2.5)};
        QVERIFY(engine->setProfiles(set));
        engine->setActiveWindow({QStringLiteral("app"), QStringLiteral("app"), QStringLiteral("t")});
        QTRY_COMPARE(server.config.sens, 2.5f);
        QTRY_VERIFY(applier->isIdle());
        server.requests.clear();
        QSignalSpy done(coord, &SaveCoordinator::done);
        coord->save();
        QTRY_COMPARE(done.count(), 1);
        QTest::qWait(150);
        for (const auto &r : server.requests) QVERIFY2(r.req != ScfgSens && r.req != CfgSave, "the profile was suspended for nothing");
        QCOMPARE(server.config.sens, 2.5f);
    }

    void needsSaveFollowsBothSources()
    {
        QSignalSpy changed(coord, &SaveCoordinator::needsSaveChanged);
        settings->setSensitivity(2.0);
        QVERIFY(coord->needsSave());
        settings->setSensitivity(1.0);
        QVERIFY(!coord->needsSave());
        profiles->load();
        profiles->addProfile();
        QVERIFY(coord->needsSave());
        QVERIFY(changed.count() >= 3);
    }

    void savesProfilesAndDeviceSettingsTogether()
    {
        profiles->load();
        profiles->addProfile();
        profiles->setCurrentName(QStringLiteral("Blender"));
        settings->setSwapYZ(true);
        QSignalSpy done(coord, &SaveCoordinator::done);
        coord->save();
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(done.at(0).at(0).toBool());
        QCOMPARE(server.config.saves, 1);
        QCOMPARE(server.config.swapYZ, 1);
        ProfileSet s;
        QString err;
        QVERIFY(ProfileStore::load(dir.filePath(QStringLiteral("p.json")), &s, &err));
        QCOMPARE(s.profiles.size(), 1);
        QCOMPARE(s.profiles[0].name, QStringLiteral("Blender"));
        QVERIFY(!coord->needsSave());
    }

    void deviceSettingsAreSavedWithProfilesSuspendedSoTheirValuesNeverLeakIn()
    {
        startDaemon();
        ProfileSet set;
        set.profiles = {profile(QStringLiteral("p"), QStringLiteral("app"), 2.5)};
        QVERIFY(engine->setProfiles(set));
        engine->setActiveWindow({QStringLiteral("app"), QStringLiteral("app"), QStringLiteral("t")});
        QTRY_COMPARE(server.config.sens, 2.5f); // the profile is live
        QTRY_VERIFY(applier->isIdle());
        server.sendCfgEvent(0); // spacenavd announces the change; the KCM reloads and shows the profile's value
        QTRY_COMPARE(settings->sensitivity(), 2.5);
        settings->setSwapYZ(true); // the user changes something unrelated and presses Apply
        QSignalSpy done(coord, &SaveCoordinator::done);
        coord->save();
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(done.at(0).at(0).toBool());
        QCOMPARE(server.config.saves, 1);
        QVERIFY(suspendedWhenSaved);          // profiles were suspended at that moment...
        QCOMPARE(sensWhenSaved, 1.0f);        // ...so the file got the user's own sensitivity, not the profile's 2.5
        QTRY_COMPARE(server.config.sens, 2.5f); // and the profile is live again afterwards
        QVERIFY(!applier->isSuspended());
    }

    void worksWithoutADaemonRunning()
    {
        settings->setSwapYZ(true);
        QSignalSpy done(coord, &SaveCoordinator::done);
        coord->save(); // no kspacemouse-daemon on the bus: nothing to suspend
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(done.at(0).at(0).toBool());
        QCOMPARE(server.config.saves, 1);
    }

    void aBadProfileStopsTheSaveBeforeTheDeviceSettingsAreTouched()
    {
        profiles->load();
        profiles->addProfile();
        profiles->setCurrentTitleRegex(QStringLiteral("(unclosed"));
        settings->setSwapYZ(true);
        QSignalSpy done(coord, &SaveCoordinator::done);
        coord->save();
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(!done.at(0).at(0).toBool());
        QVERIFY(!done.at(0).at(1).toString().isEmpty());
        QCOMPARE(server.config.saves, 0);
        QVERIFY(settings->isDirty()); // the user's edits are still there to fix and retry
    }

    void aFailedDeviceSaveStillPutsProfilesBack()
    {
        startDaemon();
        ProfileSet set;
        set.profiles = {profile(QStringLiteral("p"), QStringLiteral("app"), 2.5)};
        QVERIFY(engine->setProfiles(set));
        engine->setActiveWindow({QStringLiteral("app"), QStringLiteral("app"), QStringLiteral("t")});
        QTRY_COMPARE(server.config.sens, 2.5f);
        QTRY_VERIFY(applier->isIdle());
        settings->setSwapYZ(true);
        server.config.failReq = CfgSave;
        QSignalSpy done(coord, &SaveCoordinator::done);
        coord->save();
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(!done.at(0).at(0).toBool());
        QTRY_VERIFY(!applier->isSuspended()); // a failure must not strand the user without profiles
        QTRY_COMPARE(server.config.sens, 2.5f);
    }

    void aSecondSaveWhileBusyIsIgnored()
    {
        settings->setSwapYZ(true);
        QSignalSpy done(coord, &SaveCoordinator::done);
        coord->save();
        QVERIFY(coord->isBusy());
        coord->save();
        QTRY_COMPARE(done.count(), 1);
        QTest::qWait(100);
        QCOMPARE(done.count(), 1);
        QCOMPARE(server.config.saves, 1);
        QVERIFY(!coord->isBusy());
    }
};

QTEST_GUILESS_MAIN(TstSaveCoordinator)
#include "tst_savecoordinator.moc"
