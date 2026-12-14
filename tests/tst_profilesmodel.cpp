// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// ProfilesModel: the editable list of per-application profiles behind the KCM's Profiles tab.
#include "action.h"
#include "profilematcher.h"
#include "profilesmodel.h"
#include "profiletemplates.h"
#include "profilestore.h"

#include <QAbstractItemModelTester>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class TstProfilesModel : public QObject
{
    Q_OBJECT
    QTemporaryDir dir;
    QString path;
    ProfilesModel *m = nullptr;

    ProfileSet onDisk() const
    {
        ProfileSet s;
        QString err;
        [&] { QVERIFY2(ProfileStore::load(path, &s, &err), qPrintable(err)); }();
        return s;
    }
    void seed(const QList<Profile> &list, const QString &def = {})
    {
        QString err;
        ProfileSet s;
        s.profiles = list;
        s.defaultId = def;
        QVERIFY(ProfileStore::save(path, s, &err));
    }
    static Profile prof(const QString &id, const QString &name, const QStringList &apps = {})
    {
        Profile p;
        p.id = id; p.name = name; p.appIds = apps;
        return p;
    }

private Q_SLOTS:
    void init()
    {
        path = dir.filePath(QStringLiteral("profiles.json"));
        QFile::remove(path);
        m = new ProfilesModel(this);
        m->setStorePath(path);
    }
    void cleanup() { delete m; m = nullptr; }

    void aMissingFileIsAnEmptyList()
    {
        QVERIFY(m->load());
        QCOMPARE(m->rowCount(), 0);
        QCOMPARE(m->current(), -1);
        QVERIFY(!m->isDirty());
    }

    void loadsProfilesAndSelectsTheFirst()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("Blender"), {QStringLiteral("org.blender.Blender")}), prof(QStringLiteral("b"), QStringLiteral("FreeCAD"))}, QStringLiteral("b"));
        QVERIFY(m->load());
        QCOMPARE(m->rowCount(), 2);
        QCOMPARE(m->current(), 0);
        QCOMPARE(m->currentName(), QStringLiteral("Blender"));
        QCOMPARE(m->currentAppIds(), QStringList{QStringLiteral("org.blender.Blender")});
        QCOMPARE(m->defaultProfile(), QStringLiteral("b"));
        QCOMPARE(m->data(m->index(1), ProfilesModel::NameRole).toString(), QStringLiteral("FreeCAD"));
        QCOMPARE(m->data(m->index(0), ProfilesModel::IdRole).toString(), QStringLiteral("a"));
    }

    void templatesAreOfferedByNameAndEveryOneIsUsable()
    {
        const QStringList names = m->templateNames();
        QVERIFY(names.contains(QStringLiteral("Blender")));
        QVERIFY(names.contains(QStringLiteral("PrusaSlicer")));
        QVERIFY(names.contains(QStringLiteral("Bambu Studio")));
        QVERIFY(names.contains(QStringLiteral("OrcaSlicer")));
        QCOMPARE(names.size(), QSet<QString>(names.begin(), names.end()).size()); // no name twice
        for (const ProfileTemplate &t : profileTemplates()) {
            QVERIFY2(!t.appIds.isEmpty() && !t.classes.isEmpty(), qPrintable(t.name));
            for (double v : t.axisSensitivity) {
                QVERIFY2(v > 0.0 && v <= 4.0, qPrintable(t.name)); // inside what the settings accept
            }
            // a window of the app finds the profile the template makes
            ProfileSet set;
            Profile p;
            p.id = QStringLiteral("x");
            p.name = t.name;
            p.appIds = t.appIds;
            p.classes = t.classes;
            set.profiles.append(p);
            QCOMPARE(matchProfile(set, WindowInfo{t.appIds.first(), QString(), QString()}), QStringLiteral("x"));
            QCOMPARE(matchProfile(set, WindowInfo{QString(), t.classes.first(), QString()}), QStringLiteral("x"));
        }
    }

    void aTemplateMakesASelectedProfileWithItsMotionAndRulesThatSavesAndReloads()
    {
        seed({prof(QStringLiteral("profile-1"), QStringLiteral("Old"))});
        QVERIFY(m->load());
        const int bi = m->templateNames().indexOf(QStringLiteral("Blender"));
        const int si = m->templateNames().indexOf(QStringLiteral("PrusaSlicer"));
        QVERIFY(bi >= 0 && si >= 0);
        QCOMPARE(m->addFromTemplate(bi), 1);
        QCOMPARE(m->current(), 1);
        QCOMPARE(m->currentName(), QStringLiteral("Blender"));
        QVERIFY(m->currentAppIds().contains(QStringLiteral("org.blender.Blender")));
        QVERIFY(m->currentClasses().contains(QStringLiteral("blender")));
        QVERIFY(m->overrideAxisSensitivity());
        QVERIFY(!m->overrideSensitivity() && !m->overrideInvert() && !m->overrideSwapYZ()); // only what the template is about
        QCOMPARE(m->axisSensitivity().at(0).toDouble(), 1.0);
        QCOMPARE(m->axisSensitivity().at(3).toDouble(), 0.69); // Blender damps rotation
        QVERIFY(m->isDirty());
        QCOMPARE(m->addFromTemplate(si), 2);
        QCOMPARE(m->axisSensitivity().at(2).toDouble(), 0.26); // slicers pan harder than they zoom
        QVERIFY(m->save());
        const ProfileSet s = onDisk();
        QCOMPARE(s.profiles.size(), 3);
        QCOMPARE(s.profiles[1].name, QStringLiteral("Blender"));
        QVERIFY(s.profiles[1].motion.axisSensitivity.has_value());
        QCOMPARE((*s.profiles[1].motion.axisSensitivity)[5], 0.69);
        QVERIFY(s.profiles[1].classes.contains(QStringLiteral("blender")));
        QVERIFY(s.profiles[2].classes.contains(QStringLiteral("prusa-slicer")));
        QVERIFY(s.profiles[1].id != s.profiles[2].id);
        QVERIFY(s.profiles[1].buttons.isEmpty()); // templates do not touch buttons
        // the same template twice gives two independent, uniquely identified profiles
        QCOMPARE(m->addFromTemplate(bi), 3);
        QVERIFY(m->data(m->index(3), ProfilesModel::IdRole).toString() != m->data(m->index(1), ProfilesModel::IdRole).toString());
    }

    void aTemplateIndexOutOfRangeAddsNothing()
    {
        seed({prof(QStringLiteral("profile-1"), QStringLiteral("Old"))});
        QVERIFY(m->load());
        QCOMPARE(m->addFromTemplate(-1), -1);
        QCOMPARE(m->addFromTemplate(999), -1);
        QCOMPARE(m->rowCount(), 1);
        QVERIFY(!m->isDirty());
    }

    void addingCreatesAUniqueSelectedProfileThatSavesAndReloads()
    {
        seed({prof(QStringLiteral("profile-1"), QStringLiteral("Old"))});
        QVERIFY(m->load());
        const int row = m->addProfile();
        QCOMPARE(row, 1);
        QCOMPARE(m->current(), 1);
        QVERIFY(m->isDirty());
        QVERIFY(m->data(m->index(1), ProfilesModel::IdRole).toString() != QStringLiteral("profile-1")); // never collides
        m->setCurrentName(QStringLiteral("Blender"));
        m->addAppId(QStringLiteral("org.blender.Blender"));
        QVERIFY(m->save());
        QVERIFY(!m->isDirty());
        const ProfileSet s = onDisk();
        QCOMPARE(s.profiles.size(), 2);
        QCOMPARE(s.profiles[1].name, QStringLiteral("Blender"));
        QCOMPARE(s.profiles[1].appIds, QStringList{QStringLiteral("org.blender.Blender")});
    }

    void buttonOverridesSurviveEditingAndSavingInTheKcm()
    {
        // The KCM rewrites the whole file on Apply; per-profile button actions must not be lost on the way.
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("p.json"));
        ProfileSet set{{prof(QStringLiteral("blender"), QStringLiteral("Blender"), {QStringLiteral("org.blender.Blender")}), prof(QStringLiteral("plain"), QStringLiteral("Plain"), {QStringLiteral("x")})}, QString()};
        set.profiles[0].buttons.setAction(1, *Action::fromKeyText(QStringLiteral("ctrl+shift+z"), true));
        set.profiles[0].buttons.setNothing(0);
        QString err;
        QVERIFY(ProfileStore::save(path, set, &err));
        auto *m = new ProfilesModel(this);
        m->setStorePath(path);
        QVERIFY(m->load());
        m->setCurrent(0);
        m->setCurrentName(QStringLiteral("Renamed"));   // an edit that has nothing to do with buttons
        QVERIFY(m->save());
        ProfileSet back;
        QVERIFY(ProfileStore::load(path, &back, &err));
        QCOMPARE(back.profiles[0].name, QStringLiteral("Renamed"));
        QVERIFY(back.profiles[0].buttons.get(1).has_value());
        QCOMPARE(back.profiles[0].buttons.get(1)->action.keyText(), QStringLiteral("ctrl+shift+z"));
        QVERIFY(back.profiles[0].buttons.get(0)->nothing);
        // duplicating a profile copies its buttons too
        m->duplicateCurrent();
        QVERIFY(m->save());
        QVERIFY(ProfileStore::load(path, &back, &err));
        bool copied = false;
        for (const Profile &p : back.profiles) copied = copied || (p.id != QStringLiteral("blender") && p.buttons.get(1).has_value());
        QVERIFY(copied);
    }

    // ---- what the buttons do while a profile applies ----
    ProfilesModel *twoProfiles(QTemporaryDir &dir)
    {
        ProfileSet set{{prof(QStringLiteral("blender"), QStringLiteral("Blender"), {QStringLiteral("org.blender.Blender")}),
                        prof(QStringLiteral("plain"), QStringLiteral("Plain"), {QStringLiteral("x")})}, QString()};
        QString err;
        if (!ProfileStore::save(dir.filePath(QStringLiteral("p.json")), set, &err)) return nullptr;
        auto *m = new ProfilesModel(this);
        m->setStorePath(dir.filePath(QStringLiteral("p.json")));
        if (!m->load()) return nullptr;
        m->setCurrent(0);
        return m;
    }

    void aProfileStartsWithNoButtonsOfItsOwn()
    {
        QTemporaryDir dir;
        auto *m = twoProfiles(dir);
        QVERIFY(m);
        QVERIFY(m->buttons().isEmpty());
    }

    void settingKeysForAButtonShowsUpAndMakesTheModelDirty()
    {
        QTemporaryDir dir;
        auto *m = twoProfiles(dir);
        QVERIFY(m);
        QSignalSpy changed(m, &ProfilesModel::profileChanged);
        QVERIFY(!m->isDirty());
        QCOMPARE(m->setButtonKeys(1, QStringLiteral("ctrl+shift+z"), true), QString());
        QVERIFY(m->isDirty());
        QVERIFY(changed.count() >= 1);
        const QVariantMap b = m->buttons().value(QStringLiteral("1")).toMap();
        QCOMPARE(b.value(QStringLiteral("mode")).toString(), QStringLiteral("keys"));
        QCOMPARE(b.value(QStringLiteral("keys")).toString(), QStringLiteral("ctrl+shift+z"));
        QCOMPARE(b.value(QStringLiteral("hold")).toBool(), true);
        QVERIFY(!m->buttons().contains(QStringLiteral("0"))); // the other button is not mentioned
    }

    void aBadComboIsRefusedWithAReasonAndChangesNothing()
    {
        QTemporaryDir dir;
        auto *m = twoProfiles(dir);
        QVERIFY(m);
        const QString why = m->setButtonKeys(0, QStringLiteral("ctrl+banana"), false);
        QVERIFY(why.contains(QStringLiteral("banana")));
        QVERIFY(m->buttons().isEmpty());
        QVERIFY(!m->isDirty());
        QVERIFY(!m->setButtonKeys(0, QString(), false).isEmpty());
        QVERIFY(!m->setButtonClick(0, QStringLiteral("side"), false).isEmpty());
        QVERIFY(!m->isDirty());
        QVERIFY(!m->setButtonKeys(-1, QStringLiteral("a"), false).isEmpty()); // no such button
        QVERIFY(!m->setButtonKeys(9999, QStringLiteral("a"), false).isEmpty());
    }

    void clicksNothingAndGoingBackToTheGlobalAction()
    {
        QTemporaryDir dir;
        auto *m = twoProfiles(dir);
        QVERIFY(m);
        QCOMPARE(m->setButtonClick(0, QStringLiteral("middle"), false), QString());
        QCOMPARE(m->buttons().value(QStringLiteral("0")).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("click"));
        QCOMPARE(m->buttons().value(QStringLiteral("0")).toMap().value(QStringLiteral("mouse")).toString(), QStringLiteral("middle"));
        m->setButtonNothing(1);
        QCOMPARE(m->buttons().value(QStringLiteral("1")).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("nothing"));
        m->clearButton(0);
        m->clearButton(1);
        QVERIFY(m->buttons().isEmpty());
        QVERIFY(!m->isDirty()); // back to what is on disk
    }

    void everyButtonEditAnnouncesItselfSoThePageRefreshes()
    {
        QTemporaryDir dir;
        auto *m = twoProfiles(dir);
        QVERIFY(m);
        QSignalSpy changed(m, &ProfilesModel::profileChanged);
        m->setButtonNothing(0);
        QCOMPARE(changed.count(), 1);
        m->setButtonKeys(1, QStringLiteral("f5"), false);
        QCOMPARE(changed.count(), 2);
        m->setButtonClick(2, QStringLiteral("left"), false);
        QCOMPARE(changed.count(), 3);
        m->clearButton(0);
        QCOMPARE(changed.count(), 4);
        m->setButtonNothing(1); // replacing an existing entry counts too
        QCOMPARE(changed.count(), 5);
        m->setButtonNothing(1); // but doing the same again does not
        QCOMPARE(changed.count(), 5);
    }

    void aProfileCanScrollRunACommandOrPlayAMacro()
    {
        QTemporaryDir dir;
        auto *m = twoProfiles(dir);
        QVERIFY(m);
        QCOMPARE(m->setButtonScroll(0, QStringLiteral("left"), 2, true), QString());
        QCOMPARE(m->setButtonRun(1, QStringLiteral("firefox --new-window")), QString());
        QCOMPARE(m->setButtonMacro(2, QStringLiteral("ctrl+a; wait 50; ctrl+c")), QString());
        const QVariantMap b = m->buttons();
        QCOMPARE(b.value(QStringLiteral("0")).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("scroll"));
        QCOMPARE(b.value(QStringLiteral("0")).toMap().value(QStringLiteral("direction")).toString(), QStringLiteral("left"));
        QCOMPARE(b.value(QStringLiteral("0")).toMap().value(QStringLiteral("notches")).toInt(), 2);
        QCOMPARE(b.value(QStringLiteral("0")).toMap().value(QStringLiteral("hold")).toBool(), true);
        QCOMPARE(b.value(QStringLiteral("1")).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("run"));
        QCOMPARE(b.value(QStringLiteral("1")).toMap().value(QStringLiteral("command")).toString(), QStringLiteral("firefox --new-window"));
        QCOMPARE(b.value(QStringLiteral("2")).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("macro"));
        QCOMPARE(b.value(QStringLiteral("2")).toMap().value(QStringLiteral("macro")).toString(), QStringLiteral("ctrl+a; wait 50; ctrl+c"));
        QVERIFY(m->isDirty());
        QVERIFY(m->save());
        ProfileSet back;
        QString err;
        QVERIFY(ProfileStore::load(dir.filePath(QStringLiteral("p.json")), &back, &err));
        QCOMPARE(back.profiles[0].buttons.get(1)->action.program, QStringLiteral("firefox"));
        QCOMPARE(back.profiles[0].buttons.get(2)->action.steps.size(), 3);
    }

    void badScrollRunAndMacroInputIsRefusedWithoutChangingTheProfile()
    {
        QTemporaryDir dir;
        auto *m = twoProfiles(dir);
        QVERIFY(m);
        QVERIFY(!m->setButtonScroll(0, QStringLiteral("sideways"), 1, false).isEmpty());
        QVERIFY(!m->setButtonScroll(0, QStringLiteral("up"), 99, false).isEmpty());
        QVERIFY(!m->setButtonRun(0, QStringLiteral("a \"b")).isEmpty());
        QVERIFY(!m->setButtonMacro(0, QStringLiteral("ctrl+banana")).isEmpty());
        QVERIFY(m->buttons().isEmpty());
        QVERIFY(!m->isDirty());
        QVERIFY(!m->setButtonScroll(-1, QStringLiteral("up"), 1, false).isEmpty());
        QVERIFY(!m->setButtonRun(5000, QStringLiteral("x")).isEmpty());
        QVERIFY(!m->setButtonMacro(-1, QStringLiteral("a")).isEmpty());
    }

    void buttonsBelongToTheSelectedProfileOnly()
    {
        QTemporaryDir dir;
        auto *m = twoProfiles(dir);
        QVERIFY(m);
        m->setButtonNothing(0);
        QVERIFY(m->buttons().contains(QStringLiteral("0")));
        m->setCurrent(1);
        QVERIFY(m->buttons().isEmpty());
        m->setButtonKeys(1, QStringLiteral("f5"), false);
        m->setCurrent(0);
        QVERIFY(m->buttons().contains(QStringLiteral("0")));
        QVERIFY(!m->buttons().contains(QStringLiteral("1")));
    }

    void buttonEditsAreSavedWithTheProfiles()
    {
        QTemporaryDir dir;
        auto *m = twoProfiles(dir);
        QVERIFY(m);
        m->setButtonKeys(1, QStringLiteral("ctrl+z"), false);
        m->setButtonNothing(0);
        QVERIFY(m->save());
        ProfileSet back;
        QString err;
        QVERIFY(ProfileStore::load(dir.filePath(QStringLiteral("p.json")), &back, &err));
        QCOMPARE(back.profiles[0].buttons.get(1)->action.keyText(), QStringLiteral("ctrl+z"));
        QVERIFY(back.profiles[0].buttons.get(0)->nothing);
        m->revert(); // and reverting drops unsaved ones
        m->setButtonNothing(5);
        m->revert();
        QVERIFY(!m->buttons().contains(QStringLiteral("5")));
    }

    void withNoProfileSelectedTheButtonCallsAreHarmless()
    {
        auto *m = new ProfilesModel(this);
        QTemporaryDir dir;
        m->setStorePath(dir.filePath(QStringLiteral("none.json")));
        m->load();
        QVERIFY(!m->setButtonKeys(0, QStringLiteral("a"), false).isEmpty());
        m->setButtonNothing(0);
        m->clearButton(0);
        QVERIFY(m->buttons().isEmpty());
    }

    void aJoystickBlockSurvivesEditsDuplicatesAndSaves()
    {
        // The Profiles tab does not edit the joystick block yet; saving must still keep what a hand-edited file has.
        Profile game = prof(QStringLiteral("x4"), QStringLiteral("X4"), {QStringLiteral("x4")});
        game.joystick.enabled = true;
        Joystick::Config c;
        c.axes[0].invert = true;
        game.joystick.mapping = c;
        game.joystick.buttons = QHash<int, int>{{0, 6}};
        seed({game, prof(QStringLiteral("b"), QStringLiteral("B"))});
        QVERIFY(m->load());
        m->setCurrentName(QStringLiteral("Renamed"));
        m->addAppId(QStringLiteral("x4.exe"));
        m->duplicateCurrent(); // the copy keeps it too
        QVERIFY(m->save());
        const ProfileSet back = onDisk();
        QCOMPARE(back.profiles.size(), 3);
        QCOMPARE(back.profiles[0].name, QStringLiteral("Renamed"));
        for (int i : {0, 1}) {
            QVERIFY(back.profiles[i].joystick.enabled);
            QVERIFY(back.profiles[i].joystick.mapping->axes[0].invert);
            QCOMPARE(back.profiles[i].joystick.buttons->value(0), 6);
        }
        QVERIFY(back.profiles[2].joystick.isEmpty()); // an untouched profile stays without one
    }

    void theJoystickSwitchIsPerProfileAndSavesAndReverts()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A")), prof(QStringLiteral("b"), QStringLiteral("B"))});
        QVERIFY(m->load());
        QVERIFY(!m->joystickEnabled());
        QCOMPARE(m->joystickProfileCount(), 0);
        QSignalSpy changed(m, &ProfilesModel::profileChanged);
        m->setJoystickEnabled(true);
        QVERIFY(m->joystickEnabled());
        QVERIFY(m->isDirty());
        QCOMPARE(m->joystickProfileCount(), 1);
        QVERIFY(changed.count() >= 1);
        m->setJoystickEnabled(true); // no change: nothing more
        const int n = changed.count();
        m->setJoystickEnabled(true);
        QCOMPARE(changed.count(), n);
        m->setCurrent(1);
        QVERIFY(!m->joystickEnabled()); // the other profile is untouched
        QVERIFY(m->save());
        const ProfileSet s = onDisk();
        QVERIFY(s.profiles[0].joystick.enabled);
        QVERIFY(!s.profiles[1].joystick.enabled);
        m->setCurrent(0);
        m->setJoystickEnabled(false);
        QVERIFY(m->isDirty());
        m->revert();
        QVERIFY(m->joystickEnabled());
        QVERIFY(!m->isDirty());
    }

    void theListSummaryCountsTheJoystickSwitchAsASettingAndFollowsIt()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A"), {QStringLiteral("game")})});
        QVERIFY(m->load());
        auto summary = [this] { return m->data(m->index(0), ProfilesModel::SummaryRole).toString(); };
        QVERIFY(!summary().contains(QStringLiteral("changed")));
        QSignalSpy data(m, &QAbstractItemModel::dataChanged);
        m->setJoystickEnabled(true);
        QVERIFY2(summary().contains(QStringLiteral("1 setting changed")), qPrintable(summary()));
        QVERIFY(data.count() >= 1); // the list redraws the row
        m->setJoystickEnabled(false);
        QVERIFY(!summary().contains(QStringLiteral("changed")));
    }

    void theJoystickCountCountsEveryProfileThatTurnsItOn()
    {
        Profile a = prof(QStringLiteral("a"), QStringLiteral("A")), b = prof(QStringLiteral("b"), QStringLiteral("B")), c = prof(QStringLiteral("c"), QStringLiteral("C"));
        a.joystick.enabled = true;
        c.joystick.enabled = true;
        seed({a, b, c});
        QVERIFY(m->load());
        QCOMPARE(m->joystickProfileCount(), 2);
    }

    void everyButtonIsAJoystickButtonUntilOneIsTakenOut()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A"))});
        QVERIFY(m->load());
        for (int b : {0, 1, 5, 31}) QVERIFY(m->joystickButtonOwned(b));
        QVERIFY(!m->joystickButtonOwned(-1));
        QVERIFY(!m->joystickButtonOwned(32));
        QVERIFY(!m->isDirty());

        m->setJoystickButtonOwned(1, false); // the radial menu button keeps its action
        QVERIFY(!m->joystickButtonOwned(1));
        QVERIFY(m->joystickButtonOwned(0));
        QVERIFY(m->joystickButtonOwned(2));
        QVERIFY(m->isDirty());
        QVERIFY(m->save());
        const ProfileSet s = onDisk();
        QVERIFY(s.profiles[0].joystick.buttons.has_value());
        QCOMPARE(s.profiles[0].joystick.buttons->size(), 31);
        QVERIFY(!s.profiles[0].joystick.buttons->contains(1));
        QCOMPARE(s.profiles[0].joystick.buttons->value(0), 0);
        QCOMPARE(s.profiles[0].joystick.buttons->value(31), 31);

        m->setJoystickButtonOwned(1, true); // and back: the file is as clean as before
        QVERIFY(m->joystickButtonOwned(1));
        QVERIFY(m->save());
        QVERIFY(!onDisk().profiles[0].joystick.buttons.has_value());
    }

    void takingOutSeveralButtonsAndOutOfRangeCalls()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A"))});
        QVERIFY(m->load());
        m->setJoystickButtonOwned(0, false);
        m->setJoystickButtonOwned(1, false);
        m->setJoystickButtonOwned(-3, false); // ignored
        m->setJoystickButtonOwned(40, false);
        QVERIFY(!m->joystickButtonOwned(0));
        QVERIFY(!m->joystickButtonOwned(1));
        QVERIFY(m->joystickButtonOwned(2));
        m->setJoystickButtonOwned(0, true);
        QVERIFY(m->joystickButtonOwned(0));
        QVERIFY(!m->joystickButtonOwned(1)); // still out
    }

    void aHandMadeButtonMapIsRespected()
    {
        Profile a = prof(QStringLiteral("a"), QStringLiteral("A"));
        a.joystick.buttons = QHash<int, int>{{0, 6}, {1, 7}};
        seed({a});
        QVERIFY(m->load());
        QVERIFY(m->joystickButtonOwned(0));
        QVERIFY(m->joystickButtonOwned(1));
        QVERIFY(!m->joystickButtonOwned(2)); // not in the map: keeps its action
        m->setJoystickButtonOwned(1, false);
        QVERIFY(m->save());
        const ProfileSet s = onDisk();
        QCOMPARE(s.profiles[0].joystick.buttons->size(), 1);
        QCOMPARE(s.profiles[0].joystick.buttons->value(0), 6); // the remap of the other one stays
    }

    void outOfRangeOwnershipCallsChangeNothing()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A"))});
        QVERIFY(m->load());
        m->setJoystickButtonOwned(40, true);
        m->setJoystickButtonOwned(-1, true);
        QVERIFY(!m->isDirty());
        QVERIFY(!m->joystickButtonOwned(40));
        QVERIFY(m->save());
        QVERIFY(!onDisk().profiles[0].joystick.buttons.has_value());
    }

    void sayingAButtonIsAlreadyOwnedKeepsItsRemap()
    {
        Profile a = prof(QStringLiteral("a"), QStringLiteral("A"));
        a.joystick.buttons = QHash<int, int>{{0, 6}, {1, 7}};
        seed({a});
        QVERIFY(m->load());
        m->setJoystickButtonOwned(0, true); // already a joystick button: nothing to do
        QVERIFY(!m->isDirty());
        QVERIFY(m->save());
        QCOMPARE(onDisk().profiles[0].joystick.buttons->value(0), 6);
    }

    void aMapThatLooksLikeEveryButtonButHasAnExtraEntryIsKept()
    {
        Profile a = prof(QStringLiteral("a"), QStringLiteral("A"));
        QHash<int, int> map;
        for (int i = 0; i < 32; ++i) map.insert(i, i);
        map.insert(40, 3); // a button the file maps beyond the usual range
        a.joystick.buttons = map;
        seed({a});
        QVERIFY(m->load());
        m->setJoystickButtonOwned(5, false);
        m->setJoystickButtonOwned(5, true);
        QVERIFY(m->save());
        const ProfileSet s = onDisk();
        QVERIFY(s.profiles[0].joystick.buttons.has_value()); // not collapsed to "every button"
        QCOMPARE(s.profiles[0].joystick.buttons->value(40), 3);
    }

    void takingAButtonOutAndBackKeepsItsRemap()
    {
        Profile a = prof(QStringLiteral("a"), QStringLiteral("A"));
        a.joystick.buttons = QHash<int, int>{{0, 6}, {1, 7}}; // the reporter's mapping
        seed({a});
        QVERIFY(m->load());
        m->setJoystickButtonOwned(1, false);
        QVERIFY(!m->joystickButtonOwned(1));
        m->setJoystickButtonOwned(1, true);
        QVERIFY(m->save());
        const ProfileSet s = onDisk();
        QCOMPARE(s.profiles[0].joystick.buttons->value(1), 7); // not reset to 1
        QCOMPARE(s.profiles[0].joystick.buttons->value(0), 6);
        QVERIFY(!m->isDirty());
    }

    void theRememberedRemapIsPerProfile()
    {
        Profile a = prof(QStringLiteral("a"), QStringLiteral("A")), b = prof(QStringLiteral("b"), QStringLiteral("B"));
        a.joystick.buttons = QHash<int, int>{{1, 7}};
        b.joystick.buttons = QHash<int, int>{{1, 9}};
        seed({a, b});
        QVERIFY(m->load());
        m->setJoystickButtonOwned(1, false);
        m->setCurrent(1);
        m->setJoystickButtonOwned(1, false);
        m->setJoystickButtonOwned(1, true);
        m->setCurrent(0);
        m->setJoystickButtonOwned(1, true);
        QVERIFY(m->save());
        const ProfileSet s = onDisk();
        QCOMPARE(s.profiles[0].joystick.buttons->value(1), 7);
        QCOMPARE(s.profiles[1].joystick.buttons->value(1), 9);
    }

    void withNoProfileSelectedTheJoystickCallsAreHarmless()
    {
        QVERIFY(m->load());
        QVERIFY(!m->joystickEnabled());
        m->setJoystickEnabled(true);
        m->setJoystickButtonOwned(0, false);
        QVERIFY(!m->joystickButtonOwned(0));
        QCOMPARE(m->joystickProfileCount(), 0);
        QVERIFY(!m->isDirty());
    }

    void editingBackRestoresTheCleanState()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A"))});
        QVERIFY(m->load());
        m->setCurrentName(QStringLiteral("B"));
        QVERIFY(m->isDirty());
        m->setCurrentName(QStringLiteral("A"));
        QVERIFY(!m->isDirty());
    }

    void appIdsAndClassesAreDeduplicatedAndTrimmed()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A"))});
        QVERIFY(m->load());
        m->addAppId(QStringLiteral("  org.x.App "));
        m->addAppId(QStringLiteral("ORG.X.APP")); // same app, other case
        m->addAppId(QStringLiteral("   "));
        m->addAppId(QString());
        QCOMPARE(m->currentAppIds(), QStringList{QStringLiteral("org.x.App")});
        m->addClass(QStringLiteral("blender"));
        m->addClass(QStringLiteral("Blender"));
        QCOMPARE(m->currentClasses(), QStringList{QStringLiteral("blender")});
        m->removeAppIdAt(0);
        QVERIFY(m->currentAppIds().isEmpty());
        m->removeClassAt(7); // out of range: ignored
        QCOMPARE(m->currentClasses().size(), 1);
    }

    void duplicatingCopiesEverythingUnderANewId()
    {
        Profile p = prof(QStringLiteral("a"), QStringLiteral("Blender"), {QStringLiteral("app")});
        p.motion.sensitivity = 2.0;
        p.titleRegex = QStringLiteral("^x");
        seed({p, prof(QStringLiteral("z"), QStringLiteral("Z"))});
        QVERIFY(m->load());
        m->duplicateCurrent();
        QCOMPARE(m->rowCount(), 3);
        QCOMPARE(m->current(), 1); // right after the original
        QCOMPARE(m->currentName(), QStringLiteral("Blender (copy)"));
        QCOMPARE(m->currentAppIds(), QStringList{QStringLiteral("app")});
        QVERIFY(m->overrideSensitivity());
        QCOMPARE(m->sensitivity(), 2.0);
        QVERIFY(m->data(m->index(1), ProfilesModel::IdRole).toString() != QStringLiteral("a"));
    }

    void removingKeepsASensibleSelectionAndClearsADanglingDefault()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A")), prof(QStringLiteral("b"), QStringLiteral("B")), prof(QStringLiteral("c"), QStringLiteral("C"))}, QStringLiteral("b"));
        QVERIFY(m->load());
        m->setCurrent(1);
        m->removeCurrent();
        QCOMPARE(m->rowCount(), 2);
        QCOMPARE(m->currentName(), QStringLiteral("C")); // the one that took its place
        QCOMPARE(m->defaultProfile(), QString());        // the default pointed at the removed profile
        m->setCurrent(1);
        m->removeCurrent();
        QCOMPARE(m->currentName(), QStringLiteral("A")); // last removed: step back
        m->removeCurrent();
        QCOMPARE(m->current(), -1);
        m->removeCurrent(); // nothing selected: harmless
        QCOMPARE(m->rowCount(), 0);
    }

    void everyEditKeepsTheModelStructurallySound()
    {
        // QAbstractItemModelTester fails the test on any invalid row insert/remove/move notification.
        seed({prof(QStringLiteral("a"), QStringLiteral("A")), prof(QStringLiteral("b"), QStringLiteral("B")), prof(QStringLiteral("c"), QStringLiteral("C"))});
        QAbstractItemModelTester tester(m, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QVERIFY(m->load());
        m->moveCurrent(1);
        m->moveCurrent(1);
        m->moveCurrent(-2);
        m->duplicateCurrent();
        m->addProfile();
        m->setCurrent(1);
        m->removeCurrent();
        m->setCurrentName(QStringLiteral("renamed"));
        m->revert();
        m->removeCurrent();
        m->removeCurrent();
        m->removeCurrent();
        m->addProfile();
    }

    void movingChangesPriorityAndStopsAtTheEnds()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A")), prof(QStringLiteral("b"), QStringLiteral("B")), prof(QStringLiteral("c"), QStringLiteral("C"))});
        QVERIFY(m->load());
        m->moveCurrent(-1); // already first
        QCOMPARE(m->data(m->index(0), ProfilesModel::NameRole).toString(), QStringLiteral("A"));
        QVERIFY(!m->isDirty());
        QSignalSpy moved(m, &QAbstractItemModel::rowsMoved);
        m->moveCurrent(1);
        QCOMPARE(moved.count(), 1); // views must be told, in either direction
        QCOMPARE(m->data(m->index(0), ProfilesModel::NameRole).toString(), QStringLiteral("B"));
        QCOMPARE(m->data(m->index(1), ProfilesModel::NameRole).toString(), QStringLiteral("A"));
        QCOMPARE(m->current(), 1); // the selection follows the profile
        QVERIFY(m->isDirty());
        m->moveCurrent(5);
        QCOMPARE(m->current(), 2);
        QCOMPARE(m->currentName(), QStringLiteral("A"));
        m->moveCurrent(-1);
        QCOMPARE(moved.count(), 3);
    }

    void overridesCanBeSwitchedOnEditedAndOff()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A"))});
        QVERIFY(m->load());
        QVERIFY(!m->overrideSensitivity());
        m->setOverrideSensitivity(true);
        QCOMPARE(m->sensitivity(), 1.0); // starts neutral
        m->setSensitivity(2.5);
        m->setOverrideAxisSensitivity(true);
        m->setAxisSensitivityAt(3, 0.5);
        m->setOverrideInvert(true);
        m->setInvertedAt(0, true);
        m->setOverrideSwapYZ(true);
        m->setSwapYZ(true);
        QVERIFY(m->save());
        ProfileSet s = onDisk();
        const Profile &p = s.profiles[0];
        QCOMPARE(*p.motion.sensitivity, 2.5);
        QCOMPARE((*p.motion.axisSensitivity)[3], 0.5);
        QCOMPARE((*p.motion.axisSensitivity)[0], 1.0);
        QVERIFY((*p.motion.invert)[0]);
        QVERIFY(!(*p.motion.invert)[1]);
        QVERIFY(*p.motion.swapYZ);
        m->setOverrideSensitivity(false);
        m->setOverrideSwapYZ(false);
        QVERIFY(m->save());
        s = onDisk();
        QVERIFY(!s.profiles[0].motion.sensitivity);
        QVERIFY(!s.profiles[0].motion.swapYZ);
        QVERIFY(s.profiles[0].motion.invert); // untouched
    }

    void theWebResponseIsAnOptionalOverridePerProfileThatSavesAndReloads()
    {
        seed({prof(QStringLiteral("profile-1"), QStringLiteral("One"))});
        QVERIFY(m->load());
        QVERIFY(!m->overrideBridgeDeadZone() && !m->overrideBridgeCurve());
        m->setOverrideBridgeCurve(true);
        QVERIFY(m->isDirty());
        QCOMPARE(m->bridgeCurve(), 1.0); // switched on at "linear", then moved
        m->setBridgeCurve(1.7);
        m->setOverrideBridgeDeadZone(true);
        m->setBridgeDeadZone(12.34);
        QVERIFY(m->save());
        ProfileSet s = onDisk();
        QCOMPARE(*s.profiles[0].bridge.curve, 1.7);
        QCOMPARE(*s.profiles[0].bridge.deadZone, 12.3); // tidy: one decimal for the dead zone, two for the curve
        m->setBridgeCurve(1.234);
        QVERIFY(m->save());
        QCOMPARE(*onDisk().profiles[0].bridge.curve, 1.23);
        m->setOverrideBridgeCurve(false);
        QVERIFY(m->save());
        s = onDisk();
        QVERIFY(!s.profiles[0].bridge.curve);
        QVERIFY(s.profiles[0].bridge.deadZone); // untouched
        m->setOverrideBridgeCurve(true); // switching back on remembers the last value
        QCOMPARE(m->bridgeCurve(), 1.23);
    }

    void theWebResponseIsHeldInItsRangeAndCountsAsAnOverride()
    {
        seed({prof(QStringLiteral("profile-1"), QStringLiteral("One"))});
        QVERIFY(m->load());
        m->setOverrideBridgeCurve(true);
        m->setOverrideBridgeDeadZone(true);
        m->setBridgeCurve(99);
        m->setBridgeDeadZone(-5);
        QCOMPARE(m->bridgeCurve(), 3.0);
        QCOMPARE(m->bridgeDeadZone(), 0.0);
        m->setBridgeCurve(0.01);
        m->setBridgeDeadZone(1e6);
        QCOMPARE(m->bridgeCurve(), 0.5);
        QCOMPARE(m->bridgeDeadZone(), 100.0);
        QVERIFY(m->data(m->index(0), ProfilesModel::SummaryRole).toString().contains(QStringLiteral("2"))); // two overrides
        // and a profile with the override off shows nothing
        m->setBridgeCurve(1.5);
        m->setOverrideBridgeCurve(false);
        m->setBridgeCurve(2.0); // ignored while off
        QVERIFY(!m->overrideBridgeCurve());
    }

    void sensitivitiesAreStoredAsTidyTwoDecimalNumbers()
    {
        // A spin box divides an integer by 100: 30 / 100 is fine, but 0.1 + 0.2 style noise must not reach the file.
        seed({prof(QStringLiteral("a"), QStringLiteral("A"))});
        QVERIFY(m->load());
        m->setOverrideSensitivity(true);
        m->setSensitivity(0.1 + 0.2);
        QCOMPARE(m->sensitivity(), 0.3);
        m->setOverrideAxisSensitivity(true);
        m->setAxisSensitivityAt(2, 0.7 + 0.1);
        QCOMPARE(m->axisSensitivity().value(2).toDouble(), 0.8);
        QVERIFY(m->save());
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray json = f.readAll();
        QVERIFY2(!json.contains("0000000000"), json.constData());
    }

    void turningAnOverrideBackOnRemembersItsValue()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A"))});
        QVERIFY(m->load());
        m->setOverrideSensitivity(true);
        m->setSensitivity(3.0);
        m->setOverrideSensitivity(false);
        m->setOverrideSensitivity(true);
        QCOMPARE(m->sensitivity(), 3.0);
    }

    void aBadTitleRegexIsReportedAndBlocksSaving()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A"))});
        QVERIFY(m->load());
        m->setCurrentTitleRegex(QStringLiteral("(unclosed"));
        QVERIFY(!m->titleRegexError().isEmpty());
        QSignalSpy finished(m, &ProfilesModel::finished);
        QVERIFY(!m->save());
        QCOMPARE(finished.count(), 1);
        QVERIFY(!finished.at(0).at(0).toBool());
        QVERIFY(onDisk().profiles[0].titleRegex.isEmpty()); // file untouched
        m->setCurrentTitleRegex(QStringLiteral("^Untitled"));
        QVERIFY(m->titleRegexError().isEmpty());
        QVERIFY(m->save());
    }

    void theDefaultMustBeARealProfile()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A"))});
        QVERIFY(m->load());
        m->setDefaultProfile(QStringLiteral("nope"));
        QCOMPARE(m->defaultProfile(), QString());
        m->setDefaultProfile(QStringLiteral("a"));
        QCOMPARE(m->defaultProfile(), QStringLiteral("a"));
        QVERIFY(m->isDirty());
        QVERIFY(m->save());
        QCOMPARE(onDisk().defaultId, QStringLiteral("a"));
    }

    void revertDropsEditsAndKeepsTheSelection()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A")), prof(QStringLiteral("b"), QStringLiteral("B"))});
        QVERIFY(m->load());
        m->setCurrent(1);
        m->setCurrentName(QStringLiteral("Changed"));
        m->addProfile();
        QVERIFY(m->isDirty());
        m->revert();
        QVERIFY(!m->isDirty());
        QCOMPARE(m->rowCount(), 2);
        QCOMPARE(m->data(m->index(1), ProfilesModel::NameRole).toString(), QStringLiteral("B"));
        QCOMPARE(m->current(), 1); // the added profile (row 2) is gone: stay near it, not back at the top
        m->setCurrent(0);
        m->setCurrentName(QStringLiteral("X"));
        m->revert();
        QCOMPARE(m->current(), 0);
        QCOMPARE(m->currentName(), QStringLiteral("A")); // same profile stays selected
    }

    void aBrokenFileIsReportedAndDoesNotWipeTheList()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A"))});
        QVERIFY(m->load());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("garbage");
        f.close();
        QVERIFY(!m->load());
        QVERIFY(!m->lastError().isEmpty());
        QCOMPARE(m->rowCount(), 1);
    }

    void changesAreAnnouncedToViews()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A"))});
        QVERIFY(m->load());
        QSignalSpy data(m, &QAbstractItemModel::dataChanged);
        QSignalSpy inserted(m, &QAbstractItemModel::rowsInserted);
        QSignalSpy dirty(m, &ProfilesModel::dirtyChanged);
        m->setCurrentName(QStringLiteral("B"));
        QCOMPARE(data.count(), 1);
        QCOMPARE(dirty.count(), 1);
        m->addProfile();
        QCOMPARE(inserted.count(), 1);
    }

    void theSummaryNamesWhatAProfileMatchesAndChanges()
    {
        Profile p = prof(QStringLiteral("a"), QStringLiteral("Blender"), {QStringLiteral("org.blender.Blender")});
        p.motion.sensitivity = 2.0;
        p.motion.swapYZ = true;
        seed({p, prof(QStringLiteral("b"), QStringLiteral("Empty"))});
        QVERIFY(m->load());
        const QString s0 = m->data(m->index(0), ProfilesModel::SummaryRole).toString();
        QVERIFY(s0.contains(QStringLiteral("org.blender.Blender")));
        QVERIFY(s0.contains(QStringLiteral("2"))); // two settings changed
        QVERIFY(!m->data(m->index(1), ProfilesModel::SummaryRole).toString().isEmpty()); // never blank in a list
        QVERIFY(s0.contains(QStringLiteral("2 settings changed")));
        m->setCurrent(0);
        m->setOverrideSwapYZ(false);
        const QString s1 = m->data(m->index(0), ProfilesModel::SummaryRole).toString();
        QVERIFY2(s1.contains(QStringLiteral("1 setting changed")), qPrintable(s1)); // singular, no "(s)"
        QVERIFY(!s1.contains(QLatin1Char('(')));
    }

    void buttonOverridesCountAsChangedSettingsInTheSummary()
    {
        Profile onlyButtons = prof(QStringLiteral("a"), QStringLiteral("Slicer"), {QStringLiteral("slicer")});
        onlyButtons.buttons.setNothing(0);
        onlyButtons.buttons.setAction(1, *Action::fromKeyText(QStringLiteral("ctrl+z"), false));
        onlyButtons.buttons.setAction(2, *Action::fromMacroText(QStringLiteral("a; wait 10; b")));
        Profile both = prof(QStringLiteral("b"), QStringLiteral("Both"), {QStringLiteral("both")});
        both.motion.sensitivity = 2.0;
        both.buttons.setNothing(1);
        seed({onlyButtons, both});
        QVERIFY(m->load());
        QVERIFY2(m->data(m->index(0), ProfilesModel::SummaryRole).toString().contains(QStringLiteral("3 settings changed")),
                 qPrintable(m->data(m->index(0), ProfilesModel::SummaryRole).toString()));
        QVERIFY(m->data(m->index(1), ProfilesModel::SummaryRole).toString().contains(QStringLiteral("2 settings changed"))); // 1 motion + 1 button
        m->setCurrent(0);
        m->clearButton(0);
        m->clearButton(1);
        QVERIFY(m->data(m->index(0), ProfilesModel::SummaryRole).toString().contains(QStringLiteral("1 setting changed")));
    }

    void exposesNamesAndIdsForDropDowns()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A")), prof(QStringLiteral("b"), QStringLiteral("B"))});
        QVERIFY(m->load());
        QCOMPARE(m->profileNames(), (QStringList{QStringLiteral("A"), QStringLiteral("B")}));
        QCOMPARE(m->profileIds(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
        QSignalSpy changed(m, &ProfilesModel::profileChanged);
        m->setCurrentName(QStringLiteral("Renamed"));
        QCOMPARE(m->profileNames().value(0), QStringLiteral("Renamed"));
        QVERIFY(changed.count() >= 1); // bindings in QML re-evaluate
        changed.clear();
        m->moveCurrent(1);
        QCOMPARE(m->profileIds(), (QStringList{QStringLiteral("b"), QStringLiteral("a")}));
        QVERIFY(changed.count() >= 1);
        changed.clear();
        m->addProfile();
        QCOMPARE(m->profileNames().size(), 3);
        QVERIFY(changed.count() >= 1);
    }

    void aWindowFillsAppIdAndClass()
    {
        seed({prof(QStringLiteral("a"), QStringLiteral("A"))});
        QVERIFY(m->load());
        m->useWindow(QStringLiteral("org.freecad.FreeCAD"), QStringLiteral("FreeCAD"));
        QCOMPARE(m->currentAppIds(), QStringList{QStringLiteral("org.freecad.FreeCAD")});
        QCOMPARE(m->currentClasses(), QStringList{QStringLiteral("FreeCAD")});
        m->useWindow(QString(), QStringLiteral("blender")); // some windows have no app id
        QCOMPARE(m->currentAppIds().size(), 1);
        QCOMPARE(m->currentClasses().size(), 2);
    }
};

QTEST_GUILESS_MAIN(TstProfilesModel)
#include "tst_profilesmodel.moc"
