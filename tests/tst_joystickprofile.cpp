// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// The active profile switching the virtual joystick on and off and choosing its mapping, with a fake sender.
#include "daemoncore.h"
#include "fakejoystick.h"
#include "fakespnavserver.h"
#include "joystickprofilebinder.h"
#include "joystickservice.h"
#include "profileengine.h"

#include <QTemporaryDir>
#include <QTest>

using Axes = Joystick::Axes;

class TstJoystickProfile : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    QTemporaryDir dir;
    DaemonCore *core = nullptr;
    FakeJoystick joy;
    JoystickService *svc = nullptr;
    ProfileEngine *engine = nullptr;
    JoystickProfileBinder *binder = nullptr;

    static Profile game(const char *id, const char *app, bool joystick)
    {
        Profile p;
        p.id = QString::fromLatin1(id);
        p.name = p.id;
        p.appIds = {QString::fromLatin1(app)};
        p.joystick.enabled = joystick;
        return p;
    }
    void windowOf(const QString &app) { engine->setActiveWindow({app, QString(), QString()}); }
    void motion(int x, int y, int z, int rx, int ry, int rz) { Q_EMIT core->motion(x, y, z, rx, ry, rz, 16); }
    void press(int b) { Q_EMIT core->rawButton(b, true); }
    void setProfiles(const QList<Profile> &list, const QString &def = {})
    {
        ProfileSet set;
        set.profiles = list;
        set.defaultId = def;
        QVERIFY(engine->setProfiles(set));
    }
    static Joystick::Config inverted()
    {
        Joystick::Config c;
        c.axes[0].invert = true;
        return c;
    }

private Q_SLOTS:
    void init()
    {
        QVERIFY(server.listen());
        core = new DaemonCore(this);
        core->setSocketPath(server.path());
        joy = FakeJoystick();
        svc = new JoystickService(core, &joy, this);
        engine = new ProfileEngine(this);
        engine->setStorePath(dir.filePath(QStringLiteral("profiles.json")));
        QFile::remove(dir.filePath(QStringLiteral("profiles.json")));
        binder = new JoystickProfileBinder(engine, svc, this);
    }
    void cleanup()
    {
        delete binder;
        delete engine;
        delete svc;
        delete core;
        binder = nullptr;
        engine = nullptr;
        svc = nullptr;
        core = nullptr;
        server.stopListening();
    }

    void withoutAProfileTheJoystickIsOffAndNotCreated()
    {
        QVERIFY(!svc->enabled());
        windowOf(QStringLiteral("anything"));
        QVERIFY(!svc->enabled());
        QCOMPARE(joy.availableCalls, 0);
    }

    void aProfileThatEnablesItTurnsItOnWhileActive()
    {
        setProfiles({game("x4", "x4", true), game("editor", "editor", false)});
        windowOf(QStringLiteral("x4"));
        QVERIFY(svc->enabled());
        QCOMPARE(joy.availableCalls, 1); // the device exists from now on
        motion(120, 0, 0, 0, 0, 0);
        QCOMPARE(joy.axes[0], 120);

        windowOf(QStringLiteral("editor"));
        QVERIFY(!svc->enabled());
        QCOMPARE(joy.axes, Axes{}); // let go
        windowOf(QStringLiteral("x4"));
        QVERIFY(svc->enabled());
    }

    void leavingTheGameWindowLetsGoOfAHeldStickAndButton()
    {
        setProfiles({game("x4", "x4", true)});
        windowOf(QStringLiteral("x4"));
        motion(100, 100, 0, 0, 0, 0);
        press(0);
        windowOf(QStringLiteral("other"));
        QCOMPARE(joy.axes, Axes{});
        QVERIFY(joy.held.isEmpty());
        QVERIFY(!svc->ownsButton(0));
    }

    void aProfileWithoutTheSwitchLeavesItOff()
    {
        setProfiles({game("editor", "editor", false)});
        windowOf(QStringLiteral("editor"));
        QVERIFY(!svc->enabled());
    }

    void theProfilesMappingIsUsedAndTheDefaultComesBack()
    {
        Profile a = game("a", "a", true);
        a.joystick.mapping = inverted();
        setProfiles({a, game("b", "b", true)});
        windowOf(QStringLiteral("a"));
        motion(100, 0, 0, 0, 0, 0);
        QCOMPARE(joy.axes[0], -100);
        windowOf(QStringLiteral("b")); // no mapping of its own: the plain one
        QCOMPARE(svc->mapping(), Joystick::Config());
        motion(100, 0, 0, 0, 0, 0);
        QCOMPARE(joy.axes[0], 100);
    }

    void theProfilesButtonMapIsUsedAndTheDefaultComesBack()
    {
        Profile a = game("a", "a", true);
        a.joystick.buttons = QHash<int, int>{{0, 6}};
        setProfiles({a, game("b", "b", true)});
        windowOf(QStringLiteral("a"));
        QVERIFY(svc->ownsButton(0));
        QVERIFY(!svc->ownsButton(1)); // not in the profile's map: its action stays
        press(0);
        QCOMPARE(joy.held, QList<int>{6});
        windowOf(QStringLiteral("b"));
        QVERIFY(joy.held.isEmpty());
        QCOMPARE(svc->buttonMap(), JoystickService::identityButtonMap());
        QVERIFY(svc->ownsButton(1));
    }

    void theMappingGoesBackWhenNoProfileIsActive()
    {
        Profile a = game("a", "a", true);
        a.joystick.mapping = inverted();
        a.joystick.buttons = QHash<int, int>{{0, 6}};
        setProfiles({a});
        windowOf(QStringLiteral("a"));
        windowOf(QStringLiteral("elsewhere"));
        QCOMPARE(svc->mapping(), Joystick::Config());
        QCOMPARE(svc->buttonMap(), JoystickService::identityButtonMap());
        QVERIFY(!svc->enabled());
    }

    void theDefaultProfileApplies()
    {
        setProfiles({game("fallback", "nothing-matches-this", true)}, QStringLiteral("fallback"));
        windowOf(QStringLiteral("whatever"));
        QCOMPARE(engine->activeProfileId(), QStringLiteral("fallback"));
        QVERIFY(svc->enabled());
    }

    void editingTheActiveProfileTakesEffectAtOnce()
    {
        setProfiles({game("x4", "x4", false)});
        windowOf(QStringLiteral("x4"));
        QVERIFY(!svc->enabled());
        Profile on = game("x4", "x4", true);
        on.joystick.mapping = inverted();
        setProfiles({on}); // same id, same match: only the block changed
        QVERIFY(svc->enabled());
        motion(100, 0, 0, 0, 0, 0);
        QCOMPARE(joy.axes[0], -100);
        setProfiles({game("x4", "x4", false)});
        QVERIFY(!svc->enabled());
        QCOMPARE(joy.axes, Axes{});
    }

    void removingTheActiveProfileTurnsItOff()
    {
        setProfiles({game("x4", "x4", true)});
        windowOf(QStringLiteral("x4"));
        QVERIFY(svc->enabled());
        setProfiles({});
        QVERIFY(!svc->enabled());
    }

    void theMasterSwitchBlocksEveryProfile()
    {
        setProfiles({game("x4", "x4", true)});
        windowOf(QStringLiteral("x4"));
        QVERIFY(svc->enabled());
        binder->setAllowed(false);
        QVERIFY(!binder->allowed());
        QVERIFY(!svc->enabled());
        windowOf(QStringLiteral("other"));
        windowOf(QStringLiteral("x4"));
        QVERIFY(!svc->enabled());
        binder->setAllowed(true);
        QVERIFY(svc->enabled());
    }

    void aBinderCreatedLaterPicksUpTheActiveProfile()
    {
        delete binder;
        binder = nullptr;
        setProfiles({game("x4", "x4", true)});
        windowOf(QStringLiteral("x4"));
        QVERIFY(!svc->enabled()); // nobody was listening
        binder = new JoystickProfileBinder(engine, svc, this);
        QVERIFY(svc->enabled());
    }

    void aProfileThatSetsTheMappingMovesAHeldPuckImmediately()
    {
        Profile a = game("a", "a", true);
        Profile b = game("b", "b", true);
        b.joystick.mapping = inverted();
        setProfiles({a, b});
        windowOf(QStringLiteral("a"));
        motion(100, 0, 0, 0, 0, 0);
        QCOMPARE(joy.axes[0], 100);
        windowOf(QStringLiteral("b")); // switching between two game profiles: the stick follows the new mapping
        motion(100, 0, 0, 0, 0, 0);
        QCOMPARE(joy.axes[0], -100);
    }
};

QTEST_GUILESS_MAIN(TstJoystickProfile)
#include "tst_joystickprofile.moc"
