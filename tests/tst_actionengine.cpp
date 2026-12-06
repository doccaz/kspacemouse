// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Button presses becoming desktop input, with a fake sender: the real uinput path is never touched by tests (it would
// type into live windows).
#include "actionengine.h"
#include "daemoncore.h"
#include "fakespnavserver.h"
#include "inputsender.h"
#include "profileapplier.h"
#include "profileengine.h"
#include "radialmenu.h"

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
    QList<std::pair<int, int>> scrolls; ///< (horizontal, vertical) notches
    void scroll(int horizontal, int vertical) override { scrolls.append({horizontal, vertical}); }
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
static Action scrollAction(int direction, int notches = 1, bool hold = false)
{
    Action a;
    a.type = Action::Scroll;
    a.scrollDirection = direction;
    a.notches = notches;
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
    QList<std::pair<QString, QStringList>> launched;
    bool launchSucceeds = true;
    ButtonOverrides profile;   ///< what the (pretend) active profile says
    bool haveProfile = false;
    ProfileEngine *profiles = nullptr;
    ProfileApplier *applier = nullptr;
    RadialMenu *menu = nullptr;

    static Action radialOf(std::initializer_list<std::pair<QString, Action>> slots)
    {
        Action a;
        a.type = Action::Radial;
        for (const auto &s : slots) a.slots.push_back(RadialSlot{s.first, std::make_shared<const Action>(s.second)});
        return a;
    }
    // Push the puck at \a degrees clockwise from North, \a fraction of full travel (the menu's default axes).
    void pushPuck(double degrees, double fraction)
    {
        const double r = degrees * M_PI / 180.0;
        server.sendRawAxis(0, int(std::lround(400 * fraction * std::sin(r))));
        server.sendRawAxis(2, int(std::lround(440 * fraction * std::cos(r))));
    }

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
        launched.clear();
        launchSucceeds = true;
        engine = new ActionEngine(core, &sender, this);
        engine->setSettingsPath(dir.filePath(QStringLiteral("actions.json")));
        engine->setBridgeOwnsButtons([this] { return bridgeOwns; });
        // never start a real program from a test (the default launcher would)
        engine->setLauncher([this](const QString &program, const QStringList &args) {
            launched.append({program, args});
            return launchSucceeds;
        });
        QFile::remove(dir.filePath(QStringLiteral("actions.json")));
        profiles = new ProfileEngine(this);
        profiles->setStorePath(dir.filePath(QStringLiteral("profiles.json")));
        applier = new ProfileApplier(core, profiles, this);
        applier->setMarkerPath(dir.filePath(QStringLiteral("muted.json")));
        QFile::remove(dir.filePath(QStringLiteral("muted.json")));
        menu = new RadialMenu(core, applier, this);
    }
    void cleanup()
    {
        delete engine; delete menu; delete applier; delete profiles; delete core;
        engine = nullptr; menu = nullptr; applier = nullptr; profiles = nullptr; core = nullptr;
        server.stopListening();
    }

    // ---- radial menus ----
    void pressingARadialButtonOpensTheMenuWithItsOwnLayout()
    {
        connectCore();
        engine->setRadialMenu(menu);
        const Action r = radialOf({{QStringLiteral("Undo"), keys({KEY_LEFTCTRL, KEY_Z})}, {QString(), keys({KEY_F5})}, {QString(), click(BTN_MIDDLE)},
                                   {QString(), keys({KEY_A})}, {QString(), keys({KEY_B})}});
        QVERIFY(engine->setAction(3, r));
        press(3);
        QVERIFY(menu->isOpen());
        QCOMPARE(menu->config().slots, 8);
        QCOMPARE(menu->labels().size(), 8);
        QCOMPARE(menu->labels().at(0), QStringLiteral("Undo"));
        QCOMPARE(menu->labels().at(1), QStringLiteral("F5"));
        QVERIFY(sender.events.isEmpty()); // nothing is typed just by opening it
        release(3);
        QVERIFY(menu->isOpen()); // letting go keeps it open: it is tap to open, not hold to show
    }

    void aMenuWithFourSlotsOrFewerIsDrawnWithFour()
    {
        connectCore();
        engine->setRadialMenu(menu);
        QVERIFY(engine->setAction(3, radialOf({{QStringLiteral("Undo"), keys({KEY_LEFTCTRL, KEY_Z})}, {QStringLiteral("Redo"), keys({KEY_LEFTCTRL, KEY_Y})}})));
        press(3);
        QCOMPARE(menu->config().slots, 4);
        QCOMPARE(menu->labels().size(), 4);
    }

    void aSecondPressPicksTheLitSliceAndTypesItsAction()
    {
        connectCore();
        engine->setRadialMenu(menu);
        QVERIFY(engine->setAction(3, radialOf({{QStringLiteral("Up"), keys({KEY_A})}, {QStringLiteral("Right"), keys({KEY_LEFTCTRL, KEY_Z})}})));
        press(3);
        QTRY_COMPARE(server.config.sens, 0.0f); // every other client is silenced while it is open
        pushPuck(90, 0.5);
        QTRY_COMPARE(menu->active(), 1);
        release(3);
        press(3);
        QVERIFY(!menu->isOpen());
        QCOMPARE(sender.events, (Events{{KEY_LEFTCTRL, true}, {KEY_Z, true}, {KEY_Z, false}, {KEY_LEFTCTRL, false}})); // a tap
        QTRY_COMPARE(server.config.sens, 1.0f);
    }

    void pushingToTheRimDoesNothingUnlessTheMenuAsksForIt()
    {
        connectCore();
        engine->setRadialMenu(menu);
        QVERIFY(engine->setAction(3, radialOf({{QStringLiteral("N"), keys({KEY_A})}, {QStringLiteral("E"), keys({KEY_B})}})));
        press(3);
        QTRY_COMPARE(server.config.sens, 0.0f);
        pushPuck(0, 0.5);
        QTRY_COMPARE(menu->active(), 0);
        pushPuck(0, 1.0); // all the way out: still open, still lit, nothing sent
        QTest::qWait(100);
        QVERIFY(menu->isOpen());
        QCOMPARE(menu->active(), 0);
        QVERIFY(sender.events.empty());
        release(3);
        press(3); // the second tap picks
        QVERIFY(!menu->isOpen());
        QCOMPARE(sender.events, (Events{{KEY_A, true}, {KEY_A, false}}));
    }

    void aFlickPicksWithoutAnotherPressWhenTheMenuAsksForIt()
    {
        connectCore();
        engine->setRadialMenu(menu);
        Action radial = radialOf({{QStringLiteral("N"), keys({KEY_A})}, {QStringLiteral("E"), keys({KEY_B})}});
        radial.flick = true;
        QVERIFY(engine->setAction(3, radial));
        press(3);
        QTRY_COMPARE(server.config.sens, 0.0f);
        pushPuck(0, 0.5);
        QTRY_COMPARE(menu->active(), 0);
        pushPuck(0, 1.0);
        QTRY_VERIFY(!menu->isOpen());
        QCOMPARE(sender.events, (Events{{KEY_A, true}, {KEY_A, false}}));
    }

    void everyKindOfActionCanSitInASlice()
    {
        connectCore();
        engine->setRadialMenu(menu);
        Action run;
        run.type = Action::Run;
        run.program = QStringLiteral("dolphin");
        Action macro = *Action::fromMacroText(QStringLiteral("a; b"));
        QVERIFY(engine->setAction(3, radialOf({{QStringLiteral("run"), run}, {QStringLiteral("click"), click(BTN_RIGHT)}, {QStringLiteral("scroll"), scrollAction(Action::ScrollDown, 2)},
                                               {QStringLiteral("macro"), macro}})));
        auto pickSlice = [&](double degrees) {
            press(3);
            QVERIFY(menu->isOpen());
            pushPuck(degrees, 0.5);
            QTRY_VERIFY(menu->active() >= 0);
            press(3);
            QVERIFY(!menu->isOpen());
            QTRY_COMPARE(server.config.sens, 1.0f);
        };
        pickSlice(0);   // Run
        QCOMPARE(launched.size(), 1);
        QCOMPARE(launched.at(0).first, QStringLiteral("dolphin"));
        pickSlice(90);  // Click
        QCOMPARE(sender.events.last(), (std::pair<int, bool>{BTN_RIGHT, false}));
        pickSlice(180); // Scroll
        QCOMPARE(sender.scrolls, (QList<std::pair<int, int>>{{0, -2}}));
        sender.events.clear();
        pickSlice(270); // Macro
        QTRY_VERIFY_WITH_TIMEOUT(sender.events.contains({KEY_B, false}), 2000);
    }

    void anEmptySliceDoesNothingAndTheMenuCloses()
    {
        connectCore();
        engine->setRadialMenu(menu);
        Action r;
        r.type = Action::Radial;
        r.slots.push_back(RadialSlot{QString(), nullptr});
        r.slots.push_back(RadialSlot{QStringLiteral("E"), std::make_shared<const Action>(keys({KEY_A}))});
        QVERIFY(engine->setAction(3, r));
        press(3);
        QTRY_COMPARE(server.config.sens, 0.0f);
        pushPuck(0, 0.5); // the empty slice
        QTRY_COMPARE(menu->active(), 0);
        press(3);
        QVERIFY(!menu->isOpen());
        QVERIFY(sender.events.isEmpty());
    }

    void pressingAnotherButtonWhileItIsOpenCancelsAndDoesNotFireThatButtonsAction()
    {
        connectCore();
        engine->setRadialMenu(menu);
        QVERIFY(engine->setAction(3, radialOf({{QStringLiteral("a"), keys({KEY_A})}})));
        QVERIFY(engine->setAction(4, keys({KEY_B})));
        press(3);
        QVERIFY(menu->isOpen());
        press(4);
        QVERIFY(!menu->isOpen());
        QVERIFY(sender.events.isEmpty());
        press(4); // with the menu gone it is an ordinary button again
        QCOMPARE(sender.events, (Events{{KEY_B, true}, {KEY_B, false}}));
    }

    void anotherButtonCancelsEvenWhenASliceIsLit()
    {
        connectCore();
        engine->setRadialMenu(menu);
        QVERIFY(engine->setAction(3, radialOf({{QStringLiteral("a"), keys({KEY_A})}})));
        QVERIFY(engine->setAction(4, keys({KEY_B})));
        press(3);
        QTRY_COMPARE(server.config.sens, 0.0f);
        pushPuck(0, 0.5);
        QTRY_COMPARE(menu->active(), 0);
        QSignalSpy cancelled(menu, &RadialMenu::cancelled);
        press(4);
        QVERIFY(!menu->isOpen());
        QCOMPARE(cancelled.count(), 1);
        QVERIFY(sender.events.isEmpty()); // neither the lit slice nor the other button's action
    }

    void pausingTheDaemonOrChangingProfileClosesTheMenu()
    {
        connectCore();
        engine->setRadialMenu(menu);
        QVERIFY(engine->setAction(3, radialOf({{QStringLiteral("a"), keys({KEY_A})}})));
        press(3);
        QVERIFY(menu->isOpen());
        core->setPaused(true);
        QVERIFY(!menu->isOpen());
        core->setPaused(false);
        press(3);
        QVERIFY(menu->isOpen());
        engine->profileChanged();
        QVERIFY(!menu->isOpen());
        QTRY_COMPARE(server.config.sens, 1.0f);
    }

    void pickingASliceBeyondTheSlotsThatExistDoesNothing()
    {
        connectCore();
        engine->setRadialMenu(menu);
        // two slots are drawn as four: the third and fourth are empty
        QVERIFY(engine->setAction(3, radialOf({{QStringLiteral("a"), keys({KEY_A})}, {QStringLiteral("b"), keys({KEY_B})}})));
        press(3);
        QTRY_COMPARE(server.config.sens, 0.0f);
        pushPuck(180, 0.5); // slice 2
        QTRY_COMPARE(menu->active(), 2);
        press(3);
        QVERIFY(!menu->isOpen());
        QVERIFY(sender.events.isEmpty());
    }

    void theMenuClosesWhenTheDeviceGoesAway()
    {
        connectCore();
        engine->setRadialMenu(menu);
        QVERIFY(engine->setAction(3, radialOf({{QStringLiteral("a"), keys({KEY_A})}})));
        press(3);
        QVERIFY(menu->isOpen());
        server.setStringReply(DevName, ""); // the device is unplugged
        server.sendDevice(1, 1, 0, 0, 0);
        QTRY_VERIFY(!core->hasDevice());
        QVERIFY(!menu->isOpen());
    }

    void aPageTheBridgeIsDrivingKeepsTheButtonsSoTheMenuStaysClosed()
    {
        connectCore();
        engine->setRadialMenu(menu);
        QVERIFY(engine->setAction(3, radialOf({{QStringLiteral("a"), keys({KEY_A})}})));
        bridgeOwns = true;
        press(3);
        QVERIFY(!menu->isOpen());
    }

    void withoutAMenuAttachedARadialButtonDoesNothing()
    {
        connectCore();
        QVERIFY(engine->setAction(3, radialOf({{QStringLiteral("a"), keys({KEY_A})}})));
        press(3);
        QVERIFY(!menu->isOpen());
        QVERIFY(sender.events.isEmpty());
    }

    void aRadialButtonIsKeptAcrossSaveAndLoad()
    {
        connectCore();
        const Action r = radialOf({{QStringLiteral("Undo"), keys({KEY_LEFTCTRL, KEY_Z})}});
        QVERIFY(engine->setAction(3, r));
        ActionEngine again(core, &sender);
        again.setSettingsPath(dir.filePath(QStringLiteral("actions.json")));
        again.load();
        QVERIFY(again.bindings().get(3));
        QVERIFY(*again.bindings().get(3) == r);
    }

    void aProfileMayGiveAButtonItsOwnMenu()
    {
        connectCore();
        engine->setRadialMenu(menu);
        ButtonOverrides o;
        QVERIFY(o.setAction(3, radialOf({{QStringLiteral("P"), keys({KEY_P})}})));
        profile = o;
        haveProfile = true;
        engine->setProfileButtons([this]() -> const ButtonOverrides * { return haveProfile ? &profile : nullptr; });
        press(3);
        QVERIFY(menu->isOpen());
        QCOMPARE(menu->labels().at(0), QStringLiteral("P"));
    }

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

    // ---- scrolling ----
    void aScrollTapScrollsOnceInTheRightDirection()
    {
        connectCore();
        engine->setAction(0, scrollAction(Action::ScrollDown, 3));
        engine->setAction(1, scrollAction(Action::ScrollUp));
        engine->setAction(2, scrollAction(Action::ScrollRight, 2));
        engine->setAction(3, scrollAction(Action::ScrollLeft));
        press(0); release(0);
        QCOMPARE(sender.scrolls, (QList<std::pair<int, int>>{{0, -3}}));
        press(1); release(1);
        QCOMPARE(sender.scrolls.last(), (std::pair<int, int>{0, 1}));
        press(2); release(2);
        QCOMPARE(sender.scrolls.last(), (std::pair<int, int>{2, 0}));
        press(3); release(3);
        QCOMPARE(sender.scrolls.last(), (std::pair<int, int>{-1, 0}));
        QCOMPARE(sender.scrolls.size(), 4);
        QVERIFY(sender.events.isEmpty()); // scrolling presses no keys
    }

    void aScrollHoldKeepsScrollingUntilTheButtonComesUp()
    {
        connectCore();
        engine->setScrollRepeatInterval(15);
        engine->setAction(0, scrollAction(Action::ScrollDown, 1, true));
        press(0);
        QCOMPARE(sender.scrolls.size(), 1);           // at once
        QTRY_VERIFY_WITH_TIMEOUT(sender.scrolls.size() >= 4, 1000); // and again while held
        release(0);
        const int n = sender.scrolls.size();
        QTest::qWait(100);
        QCOMPARE(sender.scrolls.size(), n);           // stopped
    }

    void aScrollHoldStopsWhenThingsGoWrong()
    {
        connectCore();
        engine->setScrollRepeatInterval(15);
        engine->setAction(0, scrollAction(Action::ScrollUp, 1, true));
        for (int reason = 0; reason < 3; ++reason) {
            press(0);
            QTRY_VERIFY_WITH_TIMEOUT(sender.scrolls.size() >= 2, 500);
            if (reason == 0) core->setPaused(true);
            if (reason == 1) engine->profileChanged();
            if (reason == 2) engine->clearAction(0);
            const int n = sender.scrolls.size();
            QTest::qWait(80);
            QCOMPARE(sender.scrolls.size(), n);
            if (reason == 0) core->setPaused(false);
            if (reason == 2) break;
            sender.scrolls.clear();
        }
    }

    // ---- running a program ----
    void useLauncher()
    {
        engine->setLauncher([this](const QString &program, const QStringList &args) {
            launched.append({program, args});
            return launchSucceeds;
        });
    }

    void aRunActionLaunchesTheProgramWithItsArgumentsAndNoShell()
    {
        connectCore();
        useLauncher();
        engine->setAction(0, *Action::fromCommandText(QStringLiteral("notify-send \"two words\" $HOME; ls")));
        press(0);
        QCOMPARE(launched.size(), 1);
        QCOMPARE(launched.at(0).first, QStringLiteral("notify-send"));
        QCOMPARE(launched.at(0).second, (QStringList{QStringLiteral("two words"), QStringLiteral("$HOME;"), QStringLiteral("ls")})); // taken literally
        release(0);
        QCOMPARE(launched.size(), 1);                 // only on the press
        QVERIFY(sender.events.isEmpty());              // and it needs no input device
    }

    void aRunActionThatCannotStartIsReportedAndRecovers()
    {
        connectCore();
        useLauncher();
        engine->setAction(0, *Action::fromCommandText(QStringLiteral("/no/such/program")));
        launchSucceeds = false;
        QSignalSpy changed(engine, &ActionEngine::changed);
        press(0);
        QVERIFY(engine->error().contains(QStringLiteral("/no/such/program")));
        QVERIFY(changed.count() >= 1);
        release(0);
        launchSucceeds = true;
        press(0);
        QVERIFY(engine->error().isEmpty());
    }

    void aRunActionObeysTheSameRulesAsTheOthers()
    {
        server.config.bnAction[1] = int(SpnavConfig::ActionSensInc);
        connectCore();
        useLauncher();
        engine->setAction(0, *Action::fromCommandText(QStringLiteral("a")));
        engine->setAction(1, *Action::fromCommandText(QStringLiteral("b")));
        bridgeOwns = true;
        press(0);
        QVERIFY(launched.isEmpty());          // a driven page owns the buttons
        bridgeOwns = false;
        press(1);
        QVERIFY(launched.isEmpty());          // spacenavd binds it itself
        press(0);
        QCOMPARE(launched.size(), 1);
    }

    // ---- macros ----
    void aMacroPlaysItsStepsInOrderWithItsPauses()
    {
        connectCore();
        engine->setAction(0, *Action::fromMacroText(QStringLiteral("ctrl+a; wait 40; click left; scroll down 2; f5")));
        QElapsedTimer clock;
        clock.start();
        press(0);
        // the first step goes out at once, then the pause, then the rest
        QCOMPARE(sender.events.mid(0, 4), (Events{{KEY_LEFTCTRL, true}, {KEY_A, true}, {KEY_A, false}, {KEY_LEFTCTRL, false}}));
        QVERIFY(!sender.events.contains({BTN_LEFT, true}));
        QTRY_VERIFY_WITH_TIMEOUT(sender.events.contains({KEY_F5, false}), 2000);
        QVERIFY2(clock.elapsed() >= 35, "the pause was skipped");
        QCOMPARE(sender.events.mid(4), (Events{{BTN_LEFT, true}, {BTN_LEFT, false}, {KEY_F5, true}, {KEY_F5, false}}));
        QCOMPARE(sender.scrolls, (QList<std::pair<int, int>>{{0, -2}}));
        QVERIFY(sender.down().isEmpty());
    }

    void aMacroReallyWaitsForTheTimeItWasToldTo()
    {
        connectCore();
        engine->setAction(0, *Action::fromMacroText(QStringLiteral("a; wait 250; b")));
        press(0);
        QTest::qWait(120);
        QVERIFY2(!sender.events.contains({KEY_B, true}), "the second step came before the pause was over");
        QTRY_VERIFY_WITH_TIMEOUT(sender.events.contains({KEY_B, true}), 1500);
    }

    void aMacroRunsOnceNoMatterHowManyTimesTheButtonIsPressedMeanwhile()
    {
        connectCore();
        engine->setAction(0, *Action::fromMacroText(QStringLiteral("a; wait 60; b")));
        press(0);
        release(0);
        press(0);                // while it is still waiting
        release(0);
        QTRY_VERIFY_WITH_TIMEOUT(sender.events.contains({KEY_B, false}), 2000);
        QTest::qWait(100);
        QCOMPARE(sender.events.count({KEY_A, true}), 1);
        QCOMPARE(sender.events.count({KEY_B, true}), 1);
        press(0);                // once it has finished it can run again
        QTRY_COMPARE_WITH_TIMEOUT(sender.events.count({KEY_A, true}), 2, 500);
    }

    void aMacroStopsWhenThingsGoWrong()
    {
        connectCore();
        engine->setAction(0, *Action::fromMacroText(QStringLiteral("a; wait 80; b")));
        for (int reason = 0; reason < 4; ++reason) {
            sender.events.clear();
            press(0);
            QCOMPARE(sender.events.count({KEY_A, true}), 1);
            if (reason == 0) core->setPaused(true);
            if (reason == 1) engine->profileChanged();
            if (reason == 2) engine->releaseAll();
            if (reason == 3) { engine->setAction(1, *Action::fromKeyText(QStringLiteral("c"), false)); } // any configuration change
            QTest::qWait(150);
            QVERIFY2(!sender.events.contains({KEY_B, true}), qPrintable(QStringLiteral("macro went on after reason %1").arg(reason)));
            if (reason == 0) core->setPaused(false);
            release(0);
        }
    }

    void aMacroStopsWhenTheEngineGoesAway()
    {
        connectCore();
        engine->setAction(0, *Action::fromMacroText(QStringLiteral("a; wait 60; b")));
        press(0);
        delete engine;
        engine = nullptr;
        QTest::qWait(150);
        QVERIFY(!sender.events.contains({KEY_B, true})); // no timer outlived it
    }

    void aMacroWithoutAWorkingSenderDoesNothingAndSaysWhy()
    {
        sender.up = false;
        connectCore();
        engine->setAction(0, *Action::fromMacroText(QStringLiteral("a; wait 20; b")));
        press(0);
        QTest::qWait(80);
        QVERIFY(sender.events.isEmpty());
        QVERIFY(engine->error().contains(QStringLiteral("uinput")));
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
