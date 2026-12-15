// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// The joystick's global settings and how they act on the device, with a fake sender.
#include "daemoncore.h"
#include "fakejoystick.h"
#include "joystickmanager.h"
#include "profileengine.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class TstJoystickManager : public QObject
{
    Q_OBJECT
    QTemporaryDir dir;
    QString path;
    DaemonCore *core = nullptr;
    FakeJoystick joy;
    ProfileEngine *engine = nullptr;
    JoystickManager *mgr = nullptr;

    JoystickSettings onDisk() const
    {
        JoystickSettings s;
        QString err;
        [&] { QVERIFY2(JoystickSettings::load(path, &s, &err), qPrintable(err)); }();
        return s;
    }
    void gameWindow(bool on)
    {
        engine->setActiveWindow({on ? QStringLiteral("x4") : QStringLiteral("other"), QString(), QString()});
    }
    void profileThatEnables()
    {
        Profile p;
        p.id = QStringLiteral("x4");
        p.name = QStringLiteral("x4");
        p.appIds = {QStringLiteral("x4")};
        p.joystick.enabled = true;
        ProfileSet set;
        set.profiles = {p};
        QVERIFY(engine->setProfiles(set));
    }
    static JoystickIdentity ident(const QString &name, quint16 v = 0x1234, quint16 p = 0x5678)
    {
        JoystickIdentity id;
        id.name = name;
        id.vendor = v;
        id.product = p;
        return id;
    }

private Q_SLOTS:
    void init()
    {
        path = dir.filePath(QStringLiteral("joystick.json"));
        QFile::remove(path);
        core = new DaemonCore(this);
        joy = FakeJoystick();
        engine = new ProfileEngine(this);
        engine->setStorePath(dir.filePath(QStringLiteral("profiles.json")));
        QFile::remove(dir.filePath(QStringLiteral("profiles.json")));
        mgr = new JoystickManager(core, engine, &joy, this);
        mgr->setSettingsPath(path);
    }
    void cleanup()
    {
        delete mgr;
        delete engine;
        delete core;
        mgr = nullptr;
        engine = nullptr;
        core = nullptr;
    }

    // Startup: a profile that is active from the start (the default one, with no window known yet) must not get a device
    // before the saved settings are in place.
    void aDefaultProfileThatEnablesTheJoystickWaitsForTheSavedIdentity()
    {
        delete mgr;
        mgr = nullptr;
        Profile p;
        p.id = QStringLiteral("fallback");
        p.name = QStringLiteral("fallback");
        p.joystick.enabled = true;
        ProfileSet set;
        set.profiles = {p};
        set.defaultId = QStringLiteral("fallback");
        QVERIFY(engine->setProfiles(set));
        JoystickSettings saved;
        saved.identity = ident(QStringLiteral("Saved Stick"));
        QVERIFY(JoystickSettings::save(path, saved));
        joy = FakeJoystick();

        mgr = new JoystickManager(core, engine, &joy, this);
        mgr->setSettingsPath(path);
        QCOMPARE(joy.availableCalls, 0); // built, but not loaded: nothing yet
        mgr->load();
        QCOMPARE(joy.availableCalls, 1);
        QVERIFY(mgr->active());
        QCOMPARE(joy.log.first(), QStringLiteral("identity Saved Stick")); // the identity came first
        QVERIFY(joy.log.indexOf(QStringLiteral("available")) > joy.log.indexOf(QStringLiteral("identity Saved Stick")));
        QVERIFY(!joy.log.contains(QStringLiteral("destroy"))); // and the device was never made under another one
        QCOMPARE(joy.identity.name, QStringLiteral("Saved Stick"));
    }

    void aSavedMasterSwitchOffMeansNoDeviceAtAllEvenWithADefaultProfile()
    {
        delete mgr;
        mgr = nullptr;
        Profile p;
        p.id = QStringLiteral("fallback");
        p.name = QStringLiteral("fallback");
        p.joystick.enabled = true;
        ProfileSet set;
        set.profiles = {p};
        set.defaultId = QStringLiteral("fallback");
        QVERIFY(engine->setProfiles(set));
        JoystickSettings saved;
        saved.allowed = false; // and the identity is the default one
        QVERIFY(JoystickSettings::save(path, saved));
        joy = FakeJoystick();

        mgr = new JoystickManager(core, engine, &joy, this);
        mgr->setSettingsPath(path);
        mgr->load();
        QCOMPARE(joy.availableCalls, 0);
        QVERIFY(!mgr->active());
        QVERIFY(!mgr->allowed());
    }

    void loadingAgainWithTheMasterSwitchOffRemovesADeviceThatExists()
    {
        profileThatEnables();
        mgr->load();
        gameWindow(true);
        QVERIFY(mgr->active());
        JoystickSettings off;
        off.allowed = false;
        QVERIFY(JoystickSettings::save(path, off));
        const int destroyed = joy.destroyCalls;
        mgr->load();
        QVERIFY(!mgr->active());
        QVERIFY(joy.destroyCalls > destroyed);
    }

    void withoutAFileItIsAllowedWithTheDefaultIdentityAndNothingIsMade()
    {
        mgr->load();
        QVERIFY(mgr->allowed());
        QCOMPARE(mgr->identity(), JoystickIdentity());
        QVERIFY(!mgr->active());
        QVERIFY(mgr->error().isEmpty());
        QCOMPARE(joy.availableCalls, 0);
        QVERIFY(!QFile::exists(path)); // loading writes nothing
    }

    void loadingAppliesTheSavedIdentityToTheDevice()
    {
        JoystickSettings s;
        s.identity = ident(QStringLiteral("Saved Stick"));
        QVERIFY(JoystickSettings::save(path, s));
        mgr->load();
        QCOMPARE(mgr->identity(), s.identity.sanitized());
        QCOMPARE(joy.identity, s.identity.sanitized());
    }

    void aSavedMasterSwitchOffIsHonouredByProfiles()
    {
        JoystickSettings s;
        s.allowed = false;
        QVERIFY(JoystickSettings::save(path, s));
        mgr->load();
        QVERIFY(!mgr->allowed());
        profileThatEnables();
        gameWindow(true);
        QVERIFY(!mgr->active());
        QCOMPARE(joy.availableCalls, 0);
    }

    void aBadFileKeepsTheDefaultsAndIsReported()
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{oops");
        f.close();
        mgr->load();
        QVERIFY(mgr->allowed());
        QVERIFY(!mgr->error().isEmpty());
    }

    void switchingTheMasterOffSavesRemovesTheDeviceAndBlocksProfiles()
    {
        mgr->load();
        profileThatEnables();
        gameWindow(true);
        QVERIFY(mgr->active());
        QSignalSpy spy(mgr, &JoystickManager::changed);
        QVERIFY(mgr->setAllowed(false));
        QVERIFY(!mgr->allowed());
        QVERIFY(!mgr->active());
        QVERIFY(joy.destroyCalls >= 1);
        QVERIFY(spy.count() >= 1);
        QVERIFY(!onDisk().allowed);
        gameWindow(false);
        gameWindow(true);
        QVERIFY(!mgr->active()); // the profile still wants it; the master switch wins
    }

    void switchingTheMasterBackOnBringsTheDeviceBackWhileAProfileWantsIt()
    {
        mgr->load();
        profileThatEnables();
        gameWindow(true);
        const int made = joy.availableCalls;
        mgr->setAllowed(false);
        const int destroyed = joy.destroyCalls;
        mgr->setAllowed(true);
        QVERIFY(mgr->active());
        QVERIFY(joy.availableCalls > made);
        QCOMPARE(joy.destroyCalls, destroyed); // turning it on must not remove the device it just made
        QVERIFY(onDisk().allowed);
    }

    void theMasterSwitchWithNoChangeDoesNothing()
    {
        mgr->load();
        QSignalSpy spy(mgr, &JoystickManager::changed);
        QVERIFY(mgr->setAllowed(true));
        QCOMPARE(spy.count(), 0);
        QVERIFY(!QFile::exists(path));
        QCOMPARE(joy.destroyCalls, 0);
    }

    void aNewIdentityIsSavedAndGivenToTheDevice()
    {
        mgr->load();
        QVERIFY(mgr->setIdentity(ident(QStringLiteral("Other"), 0x044f, 0xb10a)));
        QCOMPARE(mgr->identity().vendor, quint16(0x044f));
        QCOMPARE(joy.identity.product, quint16(0xb10a));
        QCOMPARE(onDisk().identity.name, QStringLiteral("Other"));
        QCOMPARE(onDisk().identity.vendor, quint16(0x044f));
    }

    void aNewIdentityRemakesTheDeviceAtOnceWhileTheJoystickIsOn()
    {
        mgr->load();
        profileThatEnables();
        gameWindow(true);
        const int made = joy.availableCalls;
        mgr->setIdentity(ident(QStringLiteral("Other")));
        QVERIFY(joy.availableCalls > made); // a game started now finds the new one
        QVERIFY(joy.calls.last().kind == FakeJoystick::Call::Reset); // and nothing stayed held
    }

    void aNewIdentityDoesNotMakeADeviceWhileTheJoystickIsOff()
    {
        mgr->load();
        mgr->setIdentity(ident(QStringLiteral("Other")));
        QCOMPARE(joy.availableCalls, 0);
    }

    void aNewIdentityIsAnnounced()
    {
        mgr->load();
        QSignalSpy spy(mgr, &JoystickManager::changed);
        mgr->setIdentity(ident(QStringLiteral("Other")));
        QCOMPARE(spy.count(), 1);
    }

    void theDevicesErrorWinsOverASettingsError()
    {
        mgr->setSettingsPath(QStringLiteral("/proc/nope/joystick.json"));
        mgr->load();
        mgr->setIdentity(ident(QStringLiteral("A"))); // cannot be saved
        profileThatEnables();
        joy.ok = false;
        gameWindow(true);
        QCOMPARE(mgr->error(), joy.why);
    }

    void aMasterSwitchThatIsAlreadyOffAtLoadDoesNotNeedADevice()
    {
        JoystickSettings s;
        s.allowed = false;
        QVERIFY(JoystickSettings::save(path, s));
        mgr->load();
        QCOMPARE(joy.availableCalls, 0);
    }

    void theSameIdentityChangesNothing()
    {
        mgr->load();
        mgr->setIdentity(ident(QStringLiteral("Other")));
        const int n = joy.identities.size();
        QSignalSpy spy(mgr, &JoystickManager::changed);
        QVERIFY(mgr->setIdentity(ident(QStringLiteral("Other"))));
        QCOMPARE(joy.identities.size(), n);
        QCOMPARE(spy.count(), 0);
    }

    void anIdentityIsSanitisedBeforeItIsUsedOrSaved()
    {
        mgr->load();
        JoystickIdentity bad = ident(QStringLiteral("   "));
        bad.buttons = 500;
        mgr->setIdentity(bad);
        QCOMPARE(mgr->identity().name, JoystickIdentity().name);
        QCOMPARE(mgr->identity().buttons, JoystickIdentity::MaxButtons);
        QCOMPARE(joy.identity.buttons, JoystickIdentity::MaxButtons);
        QCOMPARE(onDisk().identity.buttons, JoystickIdentity::MaxButtons);
    }

    void aSettingThatCannotBeSavedStillAppliesAndIsReported()
    {
        mgr->setSettingsPath(QStringLiteral("/proc/nope/joystick.json"));
        mgr->load();
        QVERIFY(!mgr->setIdentity(ident(QStringLiteral("Other"))));
        QCOMPARE(mgr->identity().name, QStringLiteral("Other")); // it works for now
        QCOMPARE(joy.identity.name, QStringLiteral("Other"));
        QVERIFY(!mgr->error().isEmpty());
        QVERIFY(!mgr->setAllowed(false));
        QVERIFY(!mgr->allowed());
    }

    void aSuccessfulSaveClearsTheSettingsError()
    {
        mgr->setSettingsPath(QStringLiteral("/proc/nope/joystick.json"));
        mgr->load();
        mgr->setIdentity(ident(QStringLiteral("A")));
        QVERIFY(!mgr->error().isEmpty());
        mgr->setSettingsPath(path);
        QVERIFY(mgr->setIdentity(ident(QStringLiteral("B"))));
        QVERIFY(mgr->error().isEmpty());
    }

    void theDevicesErrorIsReportedAndAnnounced()
    {
        mgr->load();
        profileThatEnables();
        joy.ok = false;
        QSignalSpy spy(mgr, &JoystickManager::changed);
        gameWindow(true);
        QCOMPARE(mgr->error(), joy.why);
        QVERIFY(spy.count() >= 1);
    }

    void activeFollowsTheProfile()
    {
        mgr->load();
        profileThatEnables();
        QVERIFY(!mgr->active());
        gameWindow(true);
        QVERIFY(mgr->active());
        gameWindow(false);
        QVERIFY(!mgr->active());
    }

    void theServiceIsTheOneTheActionEngineAsks()
    {
        mgr->load();
        profileThatEnables();
        gameWindow(true);
        QVERIFY(mgr->service()->ownsButton(0));
        gameWindow(false);
        QVERIFY(!mgr->service()->ownsButton(0));
    }
};

QTEST_GUILESS_MAIN(TstJoystickManager)
#include "tst_joystickmanager.moc"
