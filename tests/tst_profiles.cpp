// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "action.h"
#include "profileengine.h"
#include "profilematcher.h"
#include "profilestore.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

static Profile prof(const QString &id, const QStringList &apps = {}, const QStringList &classes = {}, const QString &title = {})
{
    Profile p;
    p.id = id; p.name = id.toUpper(); p.appIds = apps; p.classes = classes; p.titleRegex = title;
    return p;
}

class TstProfiles : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    // ---- matcher ----
    void matchesAppIdCaseInsensitively()
    {
        ProfileSet s{{prof("blender", {"org.blender.Blender"})}, {}};
        QCOMPARE(matchProfile(s, {"ORG.BLENDER.BLENDER", "", ""}), QStringLiteral("blender"));
    }
    void desktopSuffixIsIgnoredOnBothSides()
    {
        ProfileSet s{{prof("freecad", {"org.freecad.FreeCAD.desktop"})}, {}};
        QCOMPARE(matchProfile(s, {"org.freecad.FreeCAD", "", ""}), QStringLiteral("freecad"));
        ProfileSet t{{prof("freecad", {"org.freecad.FreeCAD"})}, {}};
        QCOMPARE(matchProfile(t, {"org.freecad.FreeCAD.desktop", "", ""}), QStringLiteral("freecad"));
    }
    void matchesWindowClass()
    {
        ProfileSet s{{prof("blender", {}, {"blender"})}, {}};
        QCOMPARE(matchProfile(s, {"", "Blender", ""}), QStringLiteral("blender"));
    }
    void matchesTitleRegex()
    {
        ProfileSet s{{prof("onshape", {}, {}, "Onshape$")}, {}};
        QCOMPARE(matchProfile(s, {"firefox", "firefox", "Part Studio 1 - Onshape"}), QStringLiteral("onshape"));
        QCOMPARE(matchProfile(s, {"firefox", "firefox", "Something else"}), QString());
    }
    void firstMatchInListOrderWins()
    {
        ProfileSet s{{prof("a", {"x"}), prof("b", {"x"})}, {}};
        QCOMPARE(matchProfile(s, {"x", "", ""}), QStringLiteral("a"));
    }
    void profileWithoutRulesNeverMatches()
    {
        ProfileSet s{{prof("empty")}, {}};
        QCOMPARE(matchProfile(s, {"", "", ""}), QString());
        QCOMPARE(matchProfile(s, {"anything", "any", "t"}), QString());
    }
    void emptyWindowFieldsNeverMatchEmptyRuleEntries()
    {
        ProfileSet s{{prof("p", {""}, {""})}, {}};
        QCOMPARE(matchProfile(s, {"", "", ""}), QString());
    }
    void fallsBackToDefaultWhenNothingMatches()
    {
        ProfileSet s{{prof("blender", {"b"}), prof("base")}, QStringLiteral("base")};
        QCOMPARE(matchProfile(s, {"other", "", ""}), QStringLiteral("base"));
        QCOMPARE(matchProfile(s, {"b", "", ""}), QStringLiteral("blender"));
    }
    void unknownDefaultIsTreatedAsNone()
    {
        ProfileSet s{{prof("a", {"x"})}, QStringLiteral("ghost")};
        QCOMPARE(matchProfile(s, {"y", "", ""}), QString());
    }
    void invalidRegexIsIgnoredNotFatal()
    {
        ProfileSet s{{prof("bad", {}, {}, "([unclosed"), prof("good", {"g"})}, {}};
        QCOMPARE(matchProfile(s, {"g", "", "title"}), QStringLiteral("good"));
    }

    // ---- store ----
    static ProfileSet sample()
    {
        Profile b = prof("blender", {"org.blender.Blender"}, {"blender"}, "^Blender");
        b.motion.sensitivity = 1.75;
        b.motion.axisSensitivity = std::array<double, 6>{1, 2, 3, 4, 5, 6};
        b.motion.invert = std::array<bool, 6>{true, false, true, false, false, true};
        b.motion.swapYZ = true;
        return ProfileSet{{b, prof("plain", {"x"})}, QStringLiteral("plain")};
    }
    void jsonRoundTripPreservesEverything()
    {
        ProfileSet out;
        QString err;
        QVERIFY2(ProfileStore::fromJson(ProfileStore::toJson(sample()), &out, &err), qPrintable(err));
        QCOMPARE(out == sample(), true);
        QVERIFY(!out.profiles[1].motion.sensitivity.has_value()); // absent stays absent
    }
    void buttonOverridesSurviveTheRoundTripAndAreOptional()
    {
        ProfileSet set = sample();
        set.profiles[0].buttons.setAction(1, *Action::fromKeyText(QStringLiteral("ctrl+z"), false));
        set.profiles[0].buttons.setNothing(0);
        ProfileSet out;
        QString err;
        QVERIFY2(ProfileStore::fromJson(ProfileStore::toJson(set), &out, &err), qPrintable(err));
        QVERIFY(out == set);
        QVERIFY(out.profiles[0].buttons.get(1).has_value());
        QVERIFY(out.profiles[0].buttons.get(0)->nothing);
        QVERIFY(out.profiles[1].buttons.isEmpty()); // a profile without any stays without any
        // and a profile without them writes no "buttons" key at all, so files stay as they were
        QVERIFY(!ProfileStore::toJson(sample()).contains("buttons"));
    }

    void joystickBlockSurvivesTheRoundTripAndIsOptional()
    {
        ProfileSet set = sample();
        set.profiles[0].joystick.enabled = true;
        Joystick::Config c;
        c.axes[0].invert = true;
        c.axes[1].source = 2;
        c.axes[2].source = -1;
        c.axes[3].deadZone = 0.25;
        c.axes[4].curve = 1.5;
        set.profiles[0].joystick.mapping = c;
        set.profiles[0].joystick.buttons = QHash<int, int>{{0, 6}, {1, 7}};
        set.profiles[1].joystick.enabled = true; // only the switch
        ProfileSet out;
        QString err;
        QVERIFY2(ProfileStore::fromJson(ProfileStore::toJson(set), &out, &err), qPrintable(err));
        QVERIFY(out == set);
        QVERIFY(out.profiles[0].joystick.enabled);
        QCOMPARE(out.profiles[0].joystick.mapping->axes[1].source, 2);
        QCOMPARE(out.profiles[0].joystick.mapping->axes[2].source, -1);
        QCOMPARE(out.profiles[0].joystick.buttons->value(0), 6);
        QVERIFY(!out.profiles[1].joystick.mapping.has_value());
        QVERIFY(!out.profiles[1].joystick.buttons.has_value());
        // a profile without one writes no "joystick" key, so files stay as they were
        QVERIFY(!ProfileStore::toJson(sample()).contains("joystick"));
    }

    void profilesThatDifferOnlyInTheirJoystickAreDifferent()
    {
        ProfileSet a = sample(), b = sample();
        QVERIFY(a == b);
        b.profiles[0].joystick.enabled = true;
        QVERIFY(!(a == b));
        a = b;
        b.profiles[0].joystick.buttons = QHash<int, int>{{0, 1}};
        QVERIFY(!(a == b));
        a = b;
        Joystick::Config c;
        c.axes[0].curve = 2;
        b.profiles[0].joystick.mapping = c;
        QVERIFY(!(a == b));
    }

    void aJoystickBlockIsForgivingExceptForAWrongAxesCount()
    {
        ProfileSet out;
        QString err;
        // wrong types fall back, numbers are pulled into range, bad button entries are dropped
        const QByteArray ok = R"({"version":1,"profiles":[{"id":"a","name":"A","match":{"appIds":["x"]},"joystick":{
            "enabled":"yes",
            "axes":[{"source":9,"deadZone":5,"curve":0},{"invert":true},{},{},{},{"source":"x"}],
            "buttons":{"0":2,"zero":3,"-1":4,"1":99,"2":"x","3":31}}}]})";
        QVERIFY2(ProfileStore::fromJson(ok, &out, &err), qPrintable(err));
        const JoystickOverrides &j = out.profiles[0].joystick;
        QVERIFY(!j.enabled); // not a bool
        QCOMPARE(j.mapping->axes[0].source, -1);   // out of range: none
        QCOMPARE(j.mapping->axes[0].deadZone, 0.9);
        QCOMPARE(j.mapping->axes[0].curve, 0.25);
        QCOMPARE(j.mapping->axes[1].source, 1);    // missing: its own index
        QVERIFY(j.mapping->axes[1].invert);
        QCOMPARE(j.mapping->axes[5].source, 5);    // not a number: its own index
        QCOMPARE(j.buttons->size(), 2);
        QCOMPARE(j.buttons->value(0), 2);
        QCOMPARE(j.buttons->value(3), 31);

        const QByteArray wrong = R"({"version":1,"profiles":[{"id":"a","name":"A","match":{},"joystick":{"axes":[{},{}]}}]})";
        QVERIFY(!ProfileStore::fromJson(wrong, &out, &err));
        QVERIFY(err.contains(QStringLiteral("joystick")));
        QVERIFY(err.contains(QStringLiteral("'a'")));
        QVERIFY(out.profiles.isEmpty());

        // a block that is not an object is ignored
        const QByteArray notAnObject = R"({"version":1,"profiles":[{"id":"a","name":"A","match":{},"joystick":5}]})";
        QVERIFY(ProfileStore::fromJson(notAnObject, &out, &err));
        QVERIFY(out.profiles[0].joystick.isEmpty());
    }

    void bridgeOverridesSurviveTheRoundTripAndAreOptional()
    {
        ProfileSet set = sample();
        set.profiles[0].bridge.deadZone = 12.5;
        set.profiles[0].bridge.curve = 1.7;
        set.profiles[1].bridge.curve = 2.0; // only one of the two
        ProfileSet out;
        QString err;
        QVERIFY2(ProfileStore::fromJson(ProfileStore::toJson(set), &out, &err), qPrintable(err));
        QVERIFY(out == set);
        QCOMPARE(*out.profiles[0].bridge.deadZone, 12.5);
        QVERIFY(!out.profiles[1].bridge.deadZone.has_value());
        QCOMPARE(*out.profiles[1].bridge.curve, 2.0);
        // a profile without them writes no "bridge" key, so files stay as they were
        QVERIFY(!ProfileStore::toJson(sample()).contains("bridge"));
    }

    void profilesThatDifferOnlyInTheirBridgeResponseAreDifferent()
    {
        Profile a = sample().profiles[0], b = a;
        b.bridge.curve = 1.7;
        QVERIFY(!(a == b)); // the model's unsaved-changes tracking relies on this
        a.bridge.curve = 1.7;
        QVERIFY(a == b);
    }

    void aBridgeBlockWithWrongTypesIsDroppedNotFatal()
    {
        const QByteArray json = R"({"version":1,"profiles":[{"id":"a","name":"A","match":{"appIds":["x"]},"bridge":{"deadZone":"lots","curve":null}}]})";
        ProfileSet out;
        QString err;
        QVERIFY2(ProfileStore::fromJson(json, &out, &err), qPrintable(err));
        QVERIFY(!out.profiles[0].bridge.deadZone.has_value());
        QVERIFY(!out.profiles[0].bridge.curve.has_value());
    }

    void profilesThatDifferOnlyInTheirButtonsAreDifferent()
    {
        Profile a = sample().profiles[0], b = a;
        QVERIFY(a == b);
        b.buttons.setAction(0, *Action::fromKeyText(QStringLiteral("f5"), false));
        QVERIFY(!(a == b)); // the model's unsaved-changes tracking relies on this
        a.buttons.setAction(0, *Action::fromKeyText(QStringLiteral("f5"), false));
        QVERIFY(a == b);
        b.buttons.setNothing(0);
        QVERIFY(!(a == b));
    }

    void aFileWrittenBeforeButtonOverridesExistedLoadsUnchanged()
    {
        const QByteArray old = "{\"version\":1,\"profiles\":[{\"id\":\"orca-slicer\",\"name\":\"Orca Slicer\","
                               "\"match\":{\"appIds\":[\"orca-slicer\"],\"classes\":[\"orca-slicer\"]},\"motion\":{\"sensitivity\":0.3}}]}";
        ProfileSet out;
        QString err;
        QVERIFY2(ProfileStore::fromJson(old, &out, &err), qPrintable(err));
        QCOMPARE(out.profiles.size(), 1);
        QVERIFY(out.profiles[0].buttons.isEmpty());
        QCOMPARE(*out.profiles[0].motion.sensitivity, 0.3);
    }

    void badButtonOverridesAreDroppedNotFatal()
    {
        const QByteArray text = "{\"version\":1,\"profiles\":[{\"id\":\"a\",\"name\":\"A\",\"match\":{\"appIds\":[\"a\"]},"
                                "\"buttons\":{\"0\":{\"type\":\"keys\",\"keys\":[\"f5\"]},\"1\":{\"type\":\"nope\"},\"x\":7}}]}";
        ProfileSet out;
        QString err;
        QVERIFY2(ProfileStore::fromJson(text, &out, &err), qPrintable(err));
        QVERIFY(out.profiles[0].buttons.get(0).has_value());
        QVERIFY(!out.profiles[0].buttons.get(1).has_value());
        const QByteArray notAnObject = "{\"version\":1,\"profiles\":[{\"id\":\"a\",\"name\":\"A\",\"match\":{\"appIds\":[\"a\"]},\"buttons\":[1,2]}]}";
        QVERIFY2(ProfileStore::fromJson(notAnObject, &out, &err), qPrintable(err));
        QVERIFY(out.profiles[0].buttons.isEmpty());
    }

    void rejectsUnknownFutureVersion()
    {
        ProfileSet out;
        QString err;
        QVERIFY(!ProfileStore::fromJson(R"({"version": 99, "profiles": []})", &out, &err));
        QVERIFY(err.contains(QStringLiteral("version")));
    }
    void rejectsMalformedJsonAndLeavesOutputEmpty()
    {
        ProfileSet out = sample();
        QString err;
        QVERIFY(!ProfileStore::fromJson("{not json", &out, &err));
        QVERIFY(!err.isEmpty());
        QVERIFY(out.profiles.isEmpty());
    }
    void rejectsProfilesWithoutIdOrWithDuplicateIds()
    {
        ProfileSet out;
        QString err;
        QVERIFY(!ProfileStore::fromJson(R"({"version":1,"profiles":[{"name":"x"}]})", &out, &err));
        QVERIFY(!ProfileStore::fromJson(R"({"version":1,"profiles":[{"id":"a"},{"id":"a"}]})", &out, &err));
        QVERIFY(err.contains(QStringLiteral("duplicate")));
    }
    void rejectsWrongSizedAxisArrays()
    {
        ProfileSet out;
        QString err;
        QVERIFY(!ProfileStore::fromJson(
            R"({"version":1,"profiles":[{"id":"a","motion":{"axisSensitivity":[1,2,3]}}]})", &out, &err));
    }
    void missingFileIsAnEmptySetNotAnError()
    {
        ProfileSet out = sample();
        QString err;
        QVERIFY(ProfileStore::load(QStringLiteral("/nonexistent/dir/profiles.json"), &out, &err));
        QVERIFY(out.profiles.isEmpty());
    }
    void saveThenLoadViaFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("sub/profiles.json")); // parent dir is created
        QString err;
        QVERIFY2(ProfileStore::save(path, sample(), &err), qPrintable(err));
        ProfileSet out;
        QVERIFY2(ProfileStore::load(path, &out, &err), qPrintable(err));
        QVERIFY(out == sample());
        QCOMPARE(QDir(dir.filePath(QStringLiteral("sub"))).entryList(QDir::Files).size(), 1); // no temp leftovers
    }

    // ---- engine ----
    void engineSelectsProfileForActiveWindowAndSignalsOnlyOnChange()
    {
        QTemporaryDir dir;
        ProfileEngine e;
        e.setStorePath(dir.filePath(QStringLiteral("p.json")));
        QVERIFY(e.setProfiles(ProfileSet{{prof("blender", {"b"}), prof("fc", {"f"})}, {}}));
        QSignalSpy spy(&e, &ProfileEngine::activeProfileChanged);
        e.setActiveWindow({"b", "", ""});
        QCOMPARE(e.activeProfileId(), QStringLiteral("blender"));
        QCOMPARE(spy.count(), 1);
        e.setActiveWindow({"b", "", "different title"}); // same profile
        QCOMPARE(spy.count(), 1);
        e.setActiveWindow({"f", "", ""});
        QCOMPARE(spy.count(), 2);
        e.setActiveWindow({"zzz", "", ""});
        QCOMPARE(e.activeProfileId(), QString());
        QCOMPARE(spy.count(), 3);
    }
    void engineSignalsWindowChangesOnlyWhenTheWindowActuallyChanged()
    {
        ProfileEngine e;
        QSignalSpy spy(&e, &ProfileEngine::activeWindowChanged);
        e.setActiveWindow({"a", "b", "c"});
        QCOMPARE(spy.count(), 1);
        e.setActiveWindow({"a", "b", "c"}); // identical report (e.g. repeated focus event)
        QCOMPARE(spy.count(), 1);
        e.setActiveWindow({"a", "b", "d"}); // title changed, same app
        QCOMPARE(spy.count(), 2);
        QCOMPARE(e.activeWindow().title, QStringLiteral("d"));
    }
    void engineReevaluatesWhenProfilesChange()
    {
        QTemporaryDir dir;
        ProfileEngine e;
        e.setStorePath(dir.filePath(QStringLiteral("p.json")));
        e.setActiveWindow({"b", "", ""});
        QCOMPARE(e.activeProfileId(), QString());
        QSignalSpy spy(&e, &ProfileEngine::activeProfileChanged);
        QVERIFY(e.setProfiles(ProfileSet{{prof("blender", {"b"})}, {}}));
        QCOMPARE(e.activeProfileId(), QStringLiteral("blender"));
        QCOMPARE(spy.count(), 1);
    }
    void engineLoadsFromDiskAndReportsErrors()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("p.json"));
        QString err;
        QVERIFY(ProfileStore::save(path, sample(), &err));
        ProfileEngine e;
        e.setStorePath(path);
        QVERIFY(e.reload());
        QCOMPARE(e.profiles().profiles.size(), 2);

        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("garbage");
        f.close();
        QVERIFY(!e.reload());
        QVERIFY(!e.lastError().isEmpty());
        QCOMPARE(e.profiles().profiles.size(), 2); // a bad file does not wipe the working set
    }
    // ---- file watching (the KCM writes the file; the daemon follows) ----
    void watchedEngineAdoptsAnExternalSave()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("p.json"));
        ProfileEngine e;
        e.setStorePath(path);
        QVERIFY(e.reload());
        e.setWatching(true);
        QSignalSpy changed(&e, &ProfileEngine::profilesChanged);
        QString err;
        QVERIFY(ProfileStore::save(path, sample(), &err)); // another process (the KCM) writes the file
        QTRY_COMPARE(e.profiles().profiles.size(), 2);
        QCOMPARE(changed.count(), 1);
        // atomic rename replaced the inode: the next save must be noticed too
        ProfileSet more = sample();
        more.profiles.append(prof("third", {"x"}));
        QVERIFY(ProfileStore::save(path, more, &err));
        QTRY_COMPARE(e.profiles().profiles.size(), 3);
        // an in-place edit of the file that replaced the old one (not a rename) is noticed as well
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("garbage");
        f.close();
        QTRY_VERIFY(!e.lastError().isEmpty());
    }
    void watchedEngineKeepsItsSetWhenTheFileBecomesGarbage()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("p.json"));
        QString err;
        QVERIFY(ProfileStore::save(path, sample(), &err));
        ProfileEngine e;
        e.setStorePath(path);
        QVERIFY(e.reload());
        e.setWatching(true);
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("garbage");
        f.close();
        QTRY_VERIFY(!e.lastError().isEmpty());
        QCOMPARE(e.profiles().profiles.size(), 2);
    }
    void watchedEngineWorksBeforeTheFileOrItsFolderExists()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("fresh/p.json"));
        ProfileEngine e;
        e.setStorePath(path);
        e.setWatching(true);
        QString err;
        QVERIFY(ProfileStore::save(path, sample(), &err));
        QTRY_COMPARE(e.profiles().profiles.size(), 2);
    }
    void watchedEngineDoesNotAnnounceItsOwnSaveTwice()
    {
        QTemporaryDir dir;
        ProfileEngine e;
        e.setStorePath(dir.filePath(QStringLiteral("p.json")));
        e.setWatching(true);
        QSignalSpy changed(&e, &ProfileEngine::profilesChanged);
        QVERIFY(e.setProfiles(sample()));
        QTest::qWait(400); // let the watcher notice the file we just wrote
        QCOMPARE(changed.count(), 1);
    }
    void engineKeepsWorkingSetWhenSaveFails()
    {
        ProfileEngine e;
        e.setStorePath(QStringLiteral("/proc/definitely/not/writable/p.json"));
        QVERIFY(!e.setProfiles(sample()));
        QVERIFY(!e.lastError().isEmpty());
        QCOMPARE(e.profiles().profiles.size(), 0);
    }
};

QTEST_GUILESS_MAIN(TstProfiles)
#include "tst_profiles.moc"
