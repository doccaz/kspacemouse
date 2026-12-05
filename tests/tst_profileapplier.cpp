// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// ProfileApplier against the fake spacenavd: overrides are applied live on activation, the base
// is restored when the profile goes away, and users' own edits are never lost.
#include "daemoncore.h"
#include "fakespnavserver.h"
#include "profileapplier.h"
#include "profileengine.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Spnav;

class TstProfileApplier : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    QTemporaryDir dir;
    DaemonCore *core = nullptr;
    ProfileEngine *engine = nullptr;
    ProfileApplier *applier = nullptr;

    static Profile profile(const QString &id, const QString &appId)
    {
        Profile p;
        p.id = id; p.name = id; p.appIds = {appId};
        return p;
    }
    static WindowInfo win(const QString &appId) { return {appId, appId, QStringLiteral("t")}; }

    int countRequests(quint32 req) const
    {
        int n = 0;
        for (const auto &r : server.requests) n += r.req == req;
        return n;
    }
    bool settled() const { return applier->isIdle(); }
    QString markerPath() const { return dir.filePath(QStringLiteral("muted.json")); }
    static void writeMarker(const QString &path, double sens)
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QJsonDocument(QJsonObject{{QStringLiteral("sensitivity"), sens}}).toJson());
    }

    void setProfiles(const QList<Profile> &list)
    {
        ProfileSet s;
        s.profiles = list;
        QVERIFY(engine->setProfiles(s));
    }

private Q_SLOTS:
    void init()
    {
        QVERIFY(server.listen());
        server.config = {};
        server.config.sens = 1.0f;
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
        applier->setMarkerPath(markerPath());
        QFile::remove(markerPath());
    }
    void cleanup() { delete applier; delete engine; delete core; server.stopListening(); }

    void connectCore()
    {
        core->start();
        QTRY_VERIFY(core->isConnected());
        QTRY_VERIFY(core->hasDevice());
    }

    // ---- muting: other clients stand still while the radial menu reads the raw puck ----
    void mutingZeroesTheSensitivityAndUnmutingRestoresTheUsersValue()
    {
        connectCore();
        server.config.sens = 1.25f;
        applier->setMuted(true);
        QTRY_COMPARE(server.config.sens, 0.0f);
        QTRY_VERIFY(settled());
        QVERIFY(applier->isMuted());
        applier->setMuted(false);
        QTRY_COMPARE(server.config.sens, 1.25f);
        QTRY_VERIFY(settled());
        QVERIFY(!applier->isMuted());
    }

    void unmutingGoesBackToTheFocusedProfilesValueNotTheBase()
    {
        connectCore();
        server.config.sens = 1.0f;
        Profile p = profile(QStringLiteral("blender"), QStringLiteral("blender"));
        p.motion.sensitivity = 2.5;
        setProfiles({p});
        engine->setActiveWindow(win(QStringLiteral("blender")));
        QTRY_COMPARE(server.config.sens, 2.5f);
        QTRY_VERIFY(settled());
        applier->setMuted(true);
        QTRY_COMPARE(server.config.sens, 0.0f);
        applier->setMuted(false);
        QTRY_COMPARE(server.config.sens, 2.5f);
        engine->setActiveWindow(win(QStringLiteral("elsewhere")));
        QTRY_COMPARE(server.config.sens, 1.0f); // and the base was not lost to the zero
    }

    void aProfileChangeWhileMutedDoesNotUnmute()
    {
        connectCore();
        server.config.sens = 1.0f;
        Profile p = profile(QStringLiteral("blender"), QStringLiteral("blender"));
        p.motion.sensitivity = 2.5;
        setProfiles({p});
        applier->setMuted(true);
        QTRY_COMPARE(server.config.sens, 0.0f);
        engine->setActiveWindow(win(QStringLiteral("blender")));
        QTRY_VERIFY(settled());
        QCOMPARE(server.config.sens, 0.0f);
        applier->setMuted(false);
        QTRY_COMPARE(server.config.sens, 2.5f);
    }

    void aMarkerFileHoldsTheValueToRestoreOnlyWhileMuted()
    {
        connectCore();
        server.config.sens = 1.25f;
        QVERIFY(!QFile::exists(markerPath()));
        applier->setMuted(true);
        QTRY_COMPARE(server.config.sens, 0.0f);
        QVERIFY(QFile::exists(markerPath()));
        QFile f(markerPath());
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("sensitivity")).toDouble(), 1.25);
        f.close();
        applier->setMuted(false);
        QTRY_COMPARE(server.config.sens, 1.25f);
        QTRY_VERIFY(!QFile::exists(markerPath()));
    }

    void aDaemonThatDiedMutedPutsTheValueBackOnItsNextStart()
    {
        writeMarker(markerPath(), 1.5);
        server.config.sens = 0.0f; // what the dead daemon left behind
        connectCore();
        QTRY_COMPARE(server.config.sens, 1.5f);
        QTRY_VERIFY(!QFile::exists(markerPath()));
        QTRY_VERIFY(settled());
        // and 1.5 is now the user's base, not the zero
        Profile p = profile(QStringLiteral("blender"), QStringLiteral("blender"));
        p.motion.sensitivity = 2.0;
        setProfiles({p});
        engine->setActiveWindow(win(QStringLiteral("blender")));
        QTRY_COMPARE(server.config.sens, 2.0f);
        engine->setActiveWindow(win(QStringLiteral("elsewhere")));
        QTRY_COMPARE(server.config.sens, 1.5f);
    }

    void aMarkerThatCannotBeUsedIsRemovedAndChangesNothing_data()
    {
        QTest::addColumn<QByteArray>("content");
        QTest::newRow("not json") << QByteArray("not json");
        QTest::newRow("zero") << QByteArray("{\"sensitivity\":0}");
        QTest::newRow("negative") << QByteArray("{\"sensitivity\":-3}");
        QTest::newRow("huge") << QByteArray("{\"sensitivity\":1e9}");
        QTest::newRow("wrong type") << QByteArray("{\"sensitivity\":\"loud\"}");
        QTest::newRow("missing") << QByteArray("{}");
    }
    void aMarkerThatCannotBeUsedIsRemovedAndChangesNothing()
    {
        QFETCH(QByteArray, content);
        QFile f(markerPath());
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(content);
        f.close();
        server.config.sens = 1.1f;
        connectCore();
        QTRY_VERIFY(!QFile::exists(markerPath()));
        QTest::qWait(100);
        QCOMPARE(server.config.sens, 1.1f);
        applier->setMuted(true);
        QTRY_COMPARE(server.config.sens, 0.0f);
        applier->setMuted(false);
        QTRY_COMPARE(server.config.sens, 1.1f);
    }

    void mutingEndsByItselfIfNobodyUnmutes()
    {
        connectCore();
        server.config.sens = 1.25f;
        QSignalSpy spy(applier, &ProfileApplier::mutedChanged);
        applier->setMuted(true, 150);
        QTRY_COMPARE(server.config.sens, 0.0f);
        QTRY_COMPARE_WITH_TIMEOUT(server.config.sens, 1.25f, 3000); // the watchdog
        QVERIFY(!applier->isMuted());
        QVERIFY(spy.count() >= 2);
        QCOMPARE(spy.last().at(0).toBool(), false);
    }

    void unmutingEarlyStopsTheWatchdog()
    {
        connectCore();
        applier->setMuted(true, 200);
        QTRY_COMPARE(server.config.sens, 0.0f);
        applier->setMuted(false);
        QTRY_COMPARE(server.config.sens, 1.0f);
        applier->setMuted(true); // a later mute with no limit must not be cut short by the old timer
        QTRY_COMPARE(server.config.sens, 0.0f);
        QTest::qWait(400);
        QCOMPARE(server.config.sens, 0.0f);
        applier->setMuted(false);
        QTRY_COMPARE(server.config.sens, 1.0f);
    }

    void mutingBeforeTheDaemonIsReachableTakesEffectOnConnect()
    {
        server.config.sens = 1.25f;
        applier->setMuted(true);
        connectCore();
        QTRY_COMPARE(server.config.sens, 0.0f);
        applier->setMuted(false);
        QTRY_COMPARE(server.config.sens, 1.25f);
    }

    void releaseWhileMutedLeavesTheUsersValue()
    {
        connectCore();
        server.config.sens = 1.25f;
        applier->setMuted(true);
        QTRY_COMPARE(server.config.sens, 0.0f);
        QSignalSpy idle(applier, &ProfileApplier::idle);
        applier->release();
        QTRY_COMPARE(server.config.sens, 1.25f);
        QTRY_VERIFY(idle.count() >= 1);
        QVERIFY(!QFile::exists(markerPath()));
    }

    void anEditByTheUserWhileMutedBecomesTheNewBase()
    {
        connectCore();
        server.config.sens = 1.0f;
        applier->setMuted(true);
        QTRY_COMPARE(server.config.sens, 0.0f);
        QTRY_VERIFY(settled());
        server.config.sens = 3.0f; // someone (spnavcfg, the KCM) sets a value while the menu is open
        server.sendCfgEvent(GcfgSens);
        applier->setMuted(false);
        QTRY_COMPARE(server.config.sens, 3.0f); // their edit, not the old 1.0
    }

    void appliesOverridesWhenItsWindowGetsFocus()
    {
        connectCore();
        Profile p = profile(QStringLiteral("blender"), QStringLiteral("blender"));
        p.motion.sensitivity = 2.5;
        p.motion.invert = std::array<bool, 6>{true, false, false, false, false, true};
        setProfiles({p});
        engine->setActiveWindow(win(QStringLiteral("blender")));
        QTRY_COMPARE(server.config.sens, 2.5f);
        QTRY_VERIFY(settled());
        QCOMPARE(server.config.invert, (std::array<int, 6>{1, 0, 0, 0, 0, 1}));
        QCOMPARE(applier->appliedProfileId(), QStringLiteral("blender"));
    }

    void restoresTheBaseWhenNoProfileMatches()
    {
        connectCore();
        server.config.sens = 1.25f; // the user's own configuration
        Profile p = profile(QStringLiteral("blender"), QStringLiteral("blender"));
        p.motion.sensitivity = 3.0;
        p.motion.swapYZ = true;
        setProfiles({p});
        engine->setActiveWindow(win(QStringLiteral("blender")));
        QTRY_COMPARE(server.config.sens, 3.0f);
        QTRY_COMPARE(server.config.swapYZ, 1);
        engine->setActiveWindow(win(QStringLiteral("konsole")));
        QTRY_COMPARE(server.config.sens, 1.25f);
        QTRY_COMPARE(server.config.swapYZ, 0);
        QTRY_VERIFY(settled());
        QCOMPARE(applier->appliedProfileId(), QString());
    }

    void switchingProfilesNeverLeaksTheOlderOverrides()
    {
        connectCore();
        Profile a = profile(QStringLiteral("a"), QStringLiteral("appa"));
        a.motion.sensitivity = 2.0;
        Profile b = profile(QStringLiteral("b"), QStringLiteral("appb"));
        b.motion.swapYZ = true;
        setProfiles({a, b});
        engine->setActiveWindow(win(QStringLiteral("appa")));
        QTRY_COMPARE(server.config.sens, 2.0f);
        engine->setActiveWindow(win(QStringLiteral("appb")));
        QTRY_COMPARE(server.config.swapYZ, 1);
        QTRY_COMPARE(server.config.sens, 1.0f); // a's sensitivity is gone, b does not set one
        QTRY_VERIFY(settled());
    }

    void onlyTouchesWhatTheProfileOverrides()
    {
        connectCore();
        Profile p = profile(QStringLiteral("p"), QStringLiteral("app"));
        p.motion.swapYZ = true;
        setProfiles({p});
        server.requests.clear();
        engine->setActiveWindow(win(QStringLiteral("app")));
        QTRY_COMPARE(server.config.swapYZ, 1);
        QTRY_VERIFY(settled());
        QCOMPARE(countRequests(ScfgSens), 0);
        QCOMPARE(countRequests(ScfgSensAxis), 0);
        QCOMPARE(countRequests(ScfgInvert), 0);
        QCOMPARE(countRequests(ScfgGrab), 0); // not a motion setting: never written
        QCOMPARE(countRequests(ScfgLed), 0);
    }

    void aProfileWithoutOverridesChangesNothing()
    {
        connectCore();
        setProfiles({profile(QStringLiteral("plain"), QStringLiteral("app"))});
        server.requests.clear();
        engine->setActiveWindow(win(QStringLiteral("app")));
        QTest::qWait(200);
        QVERIFY(settled());
        QCOMPARE(countRequests(ScfgSens), 0);
        QCOMPARE(countRequests(ScfgInvert), 0);
        QCOMPARE(countRequests(ScfgSwapYZ), 0);
        QCOMPARE(countRequests(ScfgSensAxis), 0);
    }

    void appliesAsSoonAsTheDaemonConnects()
    {
        Profile p = profile(QStringLiteral("p"), QStringLiteral("app"));
        p.motion.sensitivity = 2.0;
        setProfiles({p});
        engine->setActiveWindow(win(QStringLiteral("app"))); // focus is known before spacenavd is reachable
        QTest::qWait(100);
        QCOMPARE(server.config.sens, 1.0f);
        connectCore();
        QTRY_COMPARE(server.config.sens, 2.0f);
    }

    void reappliesAfterTheDaemonRestartsWithItsFileSettings()
    {
        connectCore();
        server.config.sens = 1.5f;
        Profile p = profile(QStringLiteral("p"), QStringLiteral("app"));
        p.motion.sensitivity = 3.0;
        setProfiles({p});
        engine->setActiveWindow(win(QStringLiteral("app")));
        QTRY_COMPARE(server.config.sens, 3.0f);
        QTRY_VERIFY(settled());
        // spacenavd restarts and comes back with what is in its config file
        server.config.sens = 1.5f;
        core->reconnect();
        QTRY_COMPARE(server.config.sens, 3.0f);
        QTRY_VERIFY(settled());
        // and the base it remembers is the fresh one, not a stale copy
        engine->setActiveWindow(win(QStringLiteral("other")));
        QTRY_COMPARE(server.config.sens, 1.5f);
    }

    void aUsersLiveEditBecomesTheNewBase()
    {
        connectCore();
        Profile p = profile(QStringLiteral("p"), QStringLiteral("app"));
        p.motion.sensitivity = 2.5;
        setProfiles({p});
        engine->setActiveWindow(win(QStringLiteral("app")));
        QTRY_COMPARE(server.config.sens, 2.5f);
        QTRY_VERIFY(settled());
        // the KCM changes a setting the profile does not touch
        server.config.swapYZ = 1;
        server.sendCfgEvent(0);
        QTest::qWait(200);
        engine->setActiveWindow(win(QStringLiteral("other")));
        QTRY_COMPARE(server.config.sens, 1.0f);
        QTest::qWait(100);
        QCOMPARE(server.config.swapYZ, 1); // the edit survived the profile coming and going
    }

    void anEditToAnOverriddenSettingFollowsTheProfileAgain()
    {
        connectCore();
        Profile p = profile(QStringLiteral("p"), QStringLiteral("app"));
        p.motion.sensitivity = 2.5;
        setProfiles({p});
        engine->setActiveWindow(win(QStringLiteral("app")));
        QTRY_COMPARE(server.config.sens, 2.5f);
        QTRY_VERIFY(settled());
        server.config.sens = 4.0f; // someone changes the very setting the profile controls
        server.sendCfgEvent(0);
        QTRY_COMPARE(server.config.sens, 2.5f); // the profile wins while it is active
        QTRY_VERIFY(settled());
        engine->setActiveWindow(win(QStringLiteral("other")));
        QTRY_COMPARE(server.config.sens, 1.0f); // and the base was not polluted by the attempt
    }

    void ourOwnChangeEventsAreNotMistakenForUserEdits()
    {
        connectCore();
        Profile p = profile(QStringLiteral("p"), QStringLiteral("app"));
        p.motion.sensitivity = 2.5;
        setProfiles({p});
        engine->setActiveWindow(win(QStringLiteral("app")));
        QTRY_COMPARE(server.config.sens, 2.5f);
        QTRY_VERIFY(settled());
        server.sendCfgEvent(0); // spacenavd announces our own write back to us
        server.sendCfgEvent(0);
        QTest::qWait(200);
        engine->setActiveWindow(win(QStringLiteral("other")));
        QTRY_COMPARE(server.config.sens, 1.0f); // base is still 1.0, not the profile's 2.5
    }

    void rapidSwitchingEndsInTheRightState()
    {
        connectCore();
        Profile a = profile(QStringLiteral("a"), QStringLiteral("appa"));
        a.motion.sensitivity = 2.0;
        Profile b = profile(QStringLiteral("b"), QStringLiteral("appb"));
        b.motion.sensitivity = 3.0;
        setProfiles({a, b});
        for (int i = 0; i < 6; ++i) {
            engine->setActiveWindow(win(QStringLiteral("appa")));
            engine->setActiveWindow(win(QStringLiteral("appb")));
        }
        engine->setActiveWindow(win(QStringLiteral("none")));
        QTRY_VERIFY(settled());
        QTRY_COMPARE(server.config.sens, 1.0f);
        engine->setActiveWindow(win(QStringLiteral("appb")));
        QTRY_COMPARE(server.config.sens, 3.0f);
    }

    void releaseRestoresTheBaseAndReportsIdle()
    {
        connectCore();
        Profile p = profile(QStringLiteral("p"), QStringLiteral("app"));
        p.motion.sensitivity = 2.5;
        setProfiles({p});
        engine->setActiveWindow(win(QStringLiteral("app")));
        QTRY_COMPARE(server.config.sens, 2.5f);
        QTRY_VERIFY(settled());
        QSignalSpy idle(applier, &ProfileApplier::idle);
        applier->release(); // the daemon is quitting: leave spacenavd as we found it
        QTRY_VERIFY(idle.count() >= 1);
        QCOMPARE(server.config.sens, 1.0f);
        engine->setActiveWindow(win(QStringLiteral("app"))); // no longer applies anything
        QTest::qWait(150);
        QCOMPARE(server.config.sens, 1.0f);
    }

    void suspendingRestoresTheBaseAndResumingReappliesTheProfile()
    {
        connectCore();
        Profile p = profile(QStringLiteral("p"), QStringLiteral("app"));
        p.motion.sensitivity = 2.5;
        setProfiles({p});
        engine->setActiveWindow(win(QStringLiteral("app")));
        QTRY_COMPARE(server.config.sens, 2.5f);
        QTRY_VERIFY(settled());
        QSignalSpy idle(applier, &ProfileApplier::idle);
        applier->setSuspended(true); // e.g. the KCM is about to save the user's own settings
        QTRY_VERIFY(idle.count() >= 1);
        QCOMPARE(server.config.sens, 1.0f);
        QVERIFY(applier->isSuspended());
        applier->setSuspended(false);
        QTRY_COMPARE(server.config.sens, 2.5f);
        QTRY_VERIFY(settled());
    }

    void focusChangesWhileSuspendedAreRememberedNotApplied()
    {
        connectCore();
        Profile p = profile(QStringLiteral("p"), QStringLiteral("app"));
        p.motion.sensitivity = 2.5;
        setProfiles({p});
        applier->setSuspended(true);
        engine->setActiveWindow(win(QStringLiteral("app")));
        QTest::qWait(200);
        QCOMPARE(server.config.sens, 1.0f);
        applier->setSuspended(false); // the window is still focused: now it applies
        QTRY_COMPARE(server.config.sens, 2.5f);
    }

    void suspendingTwiceOrWithNothingAppliedIsHarmless()
    {
        connectCore();
        QSignalSpy idle(applier, &ProfileApplier::idle);
        applier->setSuspended(true);
        applier->setSuspended(true);
        QTRY_VERIFY(idle.count() >= 1);
        applier->setSuspended(false);
        applier->setSuspended(false);
        QTest::qWait(100);
        QVERIFY(settled());
        QCOMPARE(server.config.sens, 1.0f);
    }

    void failedWritesDoNotWedgeTheApplier()
    {
        connectCore();
        Profile p = profile(QStringLiteral("p"), QStringLiteral("app"));
        p.motion.sensitivity = 2.5;
        setProfiles({p});
        server.config.failReq = ScfgSens;
        engine->setActiveWindow(win(QStringLiteral("app")));
        QTRY_VERIFY(settled());
        server.config.failReq = 0;
        QCOMPARE(server.config.sens, 1.0f); // the write really did fail
        setProfiles({p}); // any later trigger makes it try again, even though the profile did not change
        QTRY_COMPARE(server.config.sens, 2.5f);
        QTRY_VERIFY(settled());
    }
};

QTEST_GUILESS_MAIN(TstProfileApplier)
#include "tst_profileapplier.moc"
