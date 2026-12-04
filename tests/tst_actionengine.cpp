// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Button presses becoming desktop input, with a fake sender: the real uinput path is never touched by tests (it would
// type into live windows).
#include "actionengine.h"
#include "daemoncore.h"
#include "fakespnavserver.h"
#include "inputsender.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <linux/input-event-codes.h>

using namespace Spnav;

struct FakeSender : InputSender {
    bool up = true;
    QString why = QStringLiteral("no uinput here");
    QList<std::pair<int, bool>> events; ///< (code, down)
    bool available() override { return up; }
    QString error() const override { return up ? QString() : why; }
    void press(int code) override { events.append({code, true}); }
    void release(int code) override { events.append({code, false}); }
    /// What is down right now (presses minus releases).
    QSet<int> down() const
    {
        QSet<int> d;
        for (const auto &e : events) { if (e.second) d.insert(e.first); else d.remove(e.first); }
        return d;
    }
};
using Events = QList<std::pair<int, bool>>;

static Action keys(std::initializer_list<int> codes, bool hold = false)
{
    Action a;
    a.type = Action::Keys;
    a.keys = QList<int>(codes);
    a.hold = hold;
    return a;
}
static Action click(int button, bool hold = false)
{
    Action a;
    a.type = Action::Click;
    a.mouseButton = button;
    a.hold = hold;
    return a;
}

class TstActionEngine : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    QTemporaryDir dir;
    DaemonCore *core = nullptr;
    FakeSender sender;
    ActionEngine *engine = nullptr;
    bool bridgeOwns = false;
    ButtonOverrides profile;   ///< what the (pretend) active profile says
    bool haveProfile = false;

    void connectCore()
    {
        core->start();
        QTRY_VERIFY(core->isConnected());
        QTRY_VERIFY(core->hasDevice());
        QTRY_VERIFY(engine->ready()); // knows which buttons spacenavd binds itself
    }
    void press(int b) { Q_EMIT core->rawButton(b, true); }
    void release(int b) { Q_EMIT core->rawButton(b, false); }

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
        sender = FakeSender();
        bridgeOwns = false;
        profile = ButtonOverrides();
        haveProfile = false;
        engine = new ActionEngine(core, &sender, this);
        engine->setSettingsPath(dir.filePath(QStringLiteral("actions.json")));
        engine->setBridgeOwnsButtons([this] { return bridgeOwns; });
        QFile::remove(dir.filePath(QStringLiteral("actions.json")));
    }
    void cleanup() { delete engine; delete core; engine = nullptr; core = nullptr; server.stopListening(); }

    // ---- taps and holds ----
    void aTapPressesTheKeysInOrderAndReleasesThemBackwardsAtOnce()
    {
        connectCore();
        engine->setAction(0, keys({KEY_LEFTCTRL, KEY_Z}));
        press(0);
        QCOMPARE(sender.events, (Events{{KEY_LEFTCTRL, true}, {KEY_Z, true}, {KEY_Z, false}, {KEY_LEFTCTRL, false}}));
        release(0);
        QCOMPARE(sender.events.size(), 4); // letting go adds nothing
    }

    void aHoldKeepsTheKeysDownUntilTheButtonComesUp()
    {
        connectCore();
        engine->setAction(1, keys({KEY_LEFTSHIFT, KEY_SPACE}, true));
        press(1);
        QCOMPARE(sender.events, (Events{{KEY_LEFTSHIFT, true}, {KEY_SPACE, true}}));
        QCOMPARE(sender.down(), (QSet<int>{KEY_LEFTSHIFT, KEY_SPACE}));
        release(1);
        QCOMPARE(sender.events.mid(2), (Events{{KEY_SPACE, false}, {KEY_LEFTSHIFT, false}}));
        QVERIFY(sender.down().isEmpty());
    }

    void clicksWorkAsTapAndAsHold()
    {
        connectCore();
        engine->setAction(0, click(BTN_MIDDLE));
        engine->setAction(1, click(BTN_LEFT, true));
        press(0);
        QCOMPARE(sender.events, (Events{{BTN_MIDDLE, true}, {BTN_MIDDLE, false}}));
        press(1);
        QVERIFY(sender.down().contains(BTN_LEFT));
        release(1);
        QVERIFY(sender.down().isEmpty());
    }

    void aSecondPressOfAHeldButtonAndAStrayReleaseDoNothing()
    {
        connectCore();
        engine->setAction(0, keys({KEY_A}, true));
        release(0);                       // never pressed
        QVERIFY(sender.events.isEmpty());
        press(0);
        press(0);                         // a duplicate down event
        QCOMPARE(sender.events.size(), 1);
        release(0);
        release(0);
        QCOMPARE(sender.events.size(), 2);
    }

    void aButtonWithoutAnActionDoesNothing()
    {
        connectCore();
        engine->setAction(0, keys({KEY_A}));
        press(5);
        release(5);
        QVERIFY(sender.events.isEmpty());
    }

    // ---- two held buttons share a modifier ----
    void aSharedModifierStaysDownUntilTheLastButtonThatNeedsItIsReleased()
    {
        connectCore();
        engine->setAction(0, keys({KEY_LEFTCTRL, KEY_Z}, true));
        engine->setAction(1, keys({KEY_LEFTCTRL, KEY_X}, true));
        press(0);
        press(1);
        QCOMPARE(sender.events.count({KEY_LEFTCTRL, true}), 1); // pressed once, not twice
        release(0);
        QVERIFY(sender.down().contains(KEY_LEFTCTRL));          // still needed by button 1
        QVERIFY(!sender.down().contains(KEY_Z));
        release(1);
        QVERIFY(sender.down().isEmpty());
    }

    // ---- who may act ----
    void aButtonTheBridgeIsHandlingIsLeftToTheBridge()
    {
        connectCore();
        engine->setAction(0, keys({KEY_A}));
        bridgeOwns = true;
        press(0);
        QVERIFY(sender.events.isEmpty());
        bridgeOwns = false;
        press(0);
        QCOMPARE(sender.events.size(), 2);
    }

    void aButtonSpacenavdBindsItselfIsLeftToSpacenavd()
    {
        server.config.bnAction[0] = int(SpnavConfig::ActionSensInc); // a built-in action
        server.config.kbMap[1] = 0xffbe;                              // a key press (F1)
        connectCore();
        engine->setAction(0, keys({KEY_A}));
        engine->setAction(1, keys({KEY_B}));
        engine->setAction(2, keys({KEY_C}));
        press(0);
        press(1);
        QVERIFY(sender.events.isEmpty());
        press(2);
        QCOMPARE(sender.events.size(), 2); // the free button works
    }

    void nothingHappensBeforeItIsKnownWhichButtonsSpacenavdBinds()
    {
        engine->setAction(0, keys({KEY_A})); // core not started: nothing known yet
        press(0);
        QVERIFY(sender.events.isEmpty());
        QVERIFY(!engine->ready());
    }

    void changingSpacenavdsButtonsIsNoticed()
    {
        connectCore();
        engine->setAction(0, keys({KEY_A}));
        press(0);
        QCOMPARE(sender.events.size(), 2);
        server.config.bnAction[0] = int(SpnavConfig::ActionSensInc); // someone binds it in the Buttons tab
        Q_EMIT core->config()->externallyChanged();
        QTest::qWait(150);
        QTRY_VERIFY(engine->ready());
        sender.events.clear();
        press(0);
        QVERIFY(sender.events.isEmpty());
    }

    void aPausedDaemonSendsNothing()
    {
        connectCore();
        engine->setAction(0, keys({KEY_A}));
        core->setPaused(true);
        server.sendRawButton(0, true);
        QTest::qWait(100);
        QVERIFY(sender.events.isEmpty());
    }

    // ---- per-application actions ----
    void useProfile()
    {
        engine->setProfileButtons([this]() -> const ButtonOverrides * { return haveProfile ? &profile : nullptr; });
    }

    void aProfilesActionBeatsTheGlobalOne()
    {
        connectCore();
        useProfile();
        engine->setAction(0, keys({KEY_A}));            // global
        profile.setAction(0, keys({KEY_B}));            // while this application has focus
        haveProfile = true;
        press(0);
        QCOMPARE(sender.events, (Events{{KEY_B, true}, {KEY_B, false}}));
    }

    void aProfileCanSwitchAGlobalActionOffForItsApplication()
    {
        connectCore();
        useProfile();
        engine->setAction(0, keys({KEY_A}));
        profile.setNothing(0);
        haveProfile = true;
        press(0);
        QVERIFY(sender.events.isEmpty());
        haveProfile = false;                            // another application: the global action is back
        press(0);
        QCOMPARE(sender.events.size(), 2);
    }

    void aButtonTheProfileSaysNothingAboutKeepsItsGlobalAction()
    {
        connectCore();
        useProfile();
        engine->setAction(0, keys({KEY_A}));
        engine->setAction(1, keys({KEY_C}));
        profile.setAction(0, keys({KEY_B}));
        haveProfile = true;
        press(1);
        QCOMPARE(sender.events, (Events{{KEY_C, true}, {KEY_C, false}}));
    }

    void aProfileCanGiveAnActionToAButtonThatHasNoGlobalOne()
    {
        connectCore();
        useProfile();
        profile.setAction(2, click(BTN_MIDDLE));
        haveProfile = true;
        press(2);
        QCOMPARE(sender.events, (Events{{BTN_MIDDLE, true}, {BTN_MIDDLE, false}}));
    }

    void switchingProfileReleasesWhatIsHeld()
    {
        connectCore();
        useProfile();
        profile.setAction(0, keys({KEY_LEFTSHIFT, KEY_A}, true));
        haveProfile = true;
        press(0);
        QVERIFY(!sender.down().isEmpty());
        engine->profileChanged(); // focus moved to another application
        QVERIFY(sender.down().isEmpty());
        haveProfile = false;
        release(0);               // the late release adds nothing
        QVERIFY(sender.down().isEmpty());
    }

    void aProfilesActionStillYieldsToTheBridgeAndToSpacenavd()
    {
        server.config.bnAction[1] = int(SpnavConfig::ActionSensInc);
        connectCore();
        useProfile();
        profile.setAction(0, keys({KEY_A}));
        profile.setAction(1, keys({KEY_B}));
        haveProfile = true;
        bridgeOwns = true;
        press(0);
        QVERIFY(sender.events.isEmpty());   // a driven page owns the buttons
        bridgeOwns = false;
        press(1);
        QVERIFY(sender.events.isEmpty());   // spacenavd binds it itself
        press(0);
        QCOMPARE(sender.events.size(), 2);
    }

    // ---- nothing is left stuck ----
    void everythingIsReleasedWhenTheDaemonPauses()
    {
        connectCore();
        engine->setAction(0, keys({KEY_LEFTCTRL, KEY_A}, true));
        press(0);
        QVERIFY(!sender.down().isEmpty());
        core->setPaused(true);
        QVERIFY(sender.down().isEmpty());
    }

    void everythingIsReleasedWhenTheDeviceGoesAway()
    {
        connectCore();
        engine->setAction(0, keys({KEY_LEFTSHIFT, KEY_A}, true));
        press(0);
        server.stopListening();
        QTRY_VERIFY(!core->isConnected());
        QVERIFY(sender.down().isEmpty());
        QVERIFY(!engine->ready());
    }

    void everythingIsReleasedWhenTheActionChangesOrGoes()
    {
        connectCore();
        engine->setAction(0, keys({KEY_A}, true));
        press(0);
        engine->setAction(0, keys({KEY_B}, true)); // reconfigured while held
        QVERIFY(sender.down().isEmpty());
        press(0);
        engine->clearAction(0);
        QVERIFY(sender.down().isEmpty());
        release(0); // and the late release does not release again
        QVERIFY(sender.down().isEmpty());
    }

    void everythingIsReleasedOnShutdown()
    {
        connectCore();
        engine->setAction(0, keys({KEY_LEFTCTRL}, true));
        press(0);
        engine->releaseAll(); // what the daemon calls before quitting
        QVERIFY(sender.down().isEmpty());
        delete engine;        // and destroying the engine does it too
        engine = nullptr;
    }

    void destroyingTheEngineReleasesWhatIsHeld()
    {
        connectCore();
        engine->setAction(0, keys({KEY_LEFTCTRL}, true));
        press(0);
        delete engine;
        engine = nullptr;
        QVERIFY(sender.down().isEmpty());
    }

    void aBridgeThatTakesOverMidHoldDoesNotLeaveKeysDown()
    {
        connectCore();
        engine->setAction(0, keys({KEY_A}, true));
        press(0);
        bridgeOwns = true; // a page got focus while the key was held
        release(0);        // the release must still go through
        QVERIFY(sender.down().isEmpty());
    }

    // ---- when the sender cannot work ----
    void withoutAWorkingSenderNothingIsSentAndTheReasonIsReported()
    {
        sender.up = false;
        connectCore();
        engine->setAction(0, keys({KEY_A}));
        QSignalSpy spy(engine, &ActionEngine::changed);
        press(0);
        QVERIFY(sender.events.isEmpty());
        QVERIFY(engine->error().contains(QStringLiteral("uinput")));
        QVERIFY(spy.count() >= 1);
        sender.up = true;
        press(0);
        QCOMPARE(sender.events.size(), 2); // it recovers by itself
        QVERIFY(engine->error().isEmpty());
    }

    // ---- remembering ----
    void actionsAreSavedAndComeBack()
    {
        connectCore();
        QVERIFY(engine->setAction(0, keys({KEY_LEFTCTRL, KEY_Z})));
        QVERIFY(engine->setAction(2, click(BTN_RIGHT, true)));
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("actions.json"))));
        delete engine;
        engine = new ActionEngine(core, &sender, this);
        engine->setSettingsPath(dir.filePath(QStringLiteral("actions.json")));
        engine->load();
        QVERIFY(engine->bindings().get(0) && *engine->bindings().get(0) == keys({KEY_LEFTCTRL, KEY_Z}));
        QVERIFY(engine->bindings().get(2) && *engine->bindings().get(2) == click(BTN_RIGHT, true));
        QVERIFY(engine->clearAction(0));
        delete engine;
        engine = new ActionEngine(core, &sender, this);
        engine->setSettingsPath(dir.filePath(QStringLiteral("actions.json")));
        engine->load();
        QVERIFY(!engine->bindings().get(0));
    }

    void loadingNeverCreatesAFile()
    {
        engine->load();
        QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("actions.json"))));
    }

    void aDamagedFileMeansNoActionsAndIsLeftAlone()
    {
        QFile f(dir.filePath(QStringLiteral("actions.json")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{ not json");
        f.close();
        engine->load();
        QVERIFY(engine->bindings().isEmpty());
        QFile again(dir.filePath(QStringLiteral("actions.json")));
        QVERIFY(again.open(QIODevice::ReadOnly));
        QCOMPARE(again.readAll(), QByteArray("{ not json"));
    }

    void invalidEntriesInTheFileAreDropped()
    {
        QFile f(dir.filePath(QStringLiteral("actions.json")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"version\":1,\"buttons\":{\"0\":{\"type\":\"keys\",\"keys\":[\"ctrl\",\"z\"]},\"1\":{\"type\":\"keys\",\"keys\":[\"nope\"]},\"x\":5}}");
        f.close();
        engine->load();
        QVERIFY(engine->bindings().get(0));
        QVERIFY(!engine->bindings().get(1));
    }

    void aFileThatCannotBeWrittenDoesNotBreakTheEngine()
    {
        connectCore();
        engine->setSettingsPath(QStringLiteral("/proc/nope/actions.json"));
        QVERIFY(engine->setAction(0, keys({KEY_A}))); // still takes effect
        press(0);
        QCOMPARE(sender.events.size(), 2);
    }
};

QTEST_GUILESS_MAIN(TstActionEngine)
#include "tst_actionengine.moc"
