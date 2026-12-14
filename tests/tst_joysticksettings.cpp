// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "joysticksettings.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

class TstJoystickSettings : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void theDefaultsAreAllowedAndAnAttack3()
    {
        const JoystickSettings s;
        QVERIFY(s.allowed);
        QCOMPARE(s.identity, JoystickIdentity());
        QCOMPARE(s.identity.vendor, quint16(0x046d));
    }

    void itSurvivesTheRoundTrip()
    {
        JoystickSettings s;
        s.allowed = false;
        s.identity.name = QStringLiteral("My Stick");
        s.identity.vendor = 0x044f;
        s.identity.product = 0xb10a;
        s.identity.version = 0x0042;
        s.identity.buttons = 20;
        JoystickSettings back;
        QString err;
        QVERIFY2(JoystickSettings::fromJson(s.toJson(), &back, &err), qPrintable(err));
        QCOMPARE(back, s);
    }

    void aMissingFileIsTheDefaults()
    {
        QTemporaryDir dir;
        JoystickSettings s;
        s.allowed = false;
        QString err;
        QVERIFY(JoystickSettings::load(dir.filePath(QStringLiteral("nope.json")), &s, &err));
        QCOMPARE(s, JoystickSettings());
        QVERIFY(err.isEmpty());
    }

    void savingCreatesTheDirectoryAndLoadsBack()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("sub/dir/joystick.json"));
        JoystickSettings s;
        s.identity.name = QStringLiteral("Saved");
        QString err;
        QVERIFY2(JoystickSettings::save(path, s, &err), qPrintable(err));
        JoystickSettings back;
        QVERIFY2(JoystickSettings::load(path, &back, &err), qPrintable(err));
        QCOMPARE(back, s);
    }

    void savingToAnUnwritablePlaceFailsWithAReason()
    {
        QString err;
        QVERIFY(!JoystickSettings::save(QStringLiteral("/proc/nope/joystick.json"), JoystickSettings(), &err));
        QVERIFY(!err.isEmpty());
    }

    void aDocumentThatIsNotOurFormatIsRefused()
    {
        JoystickSettings s;
        s.allowed = false;
        QString err;
        QVERIFY(!JoystickSettings::fromJson("not json", &s, &err));
        QVERIFY(err.contains(QStringLiteral("JSON")));
        QCOMPARE(s, JoystickSettings()); // the defaults, not half of something
        QVERIFY(!JoystickSettings::fromJson("[1,2]", &s, &err));
        QVERIFY(!JoystickSettings::fromJson(R"({"allowed":false})", &s, &err));
        QVERIFY(!JoystickSettings::fromJson(R"({"version":2,"allowed":false})", &s, &err));
        QVERIFY(err.contains(QStringLiteral("version")));
    }

    void badValuesTakeTheDefaultOrAreClamped_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::addColumn<bool>("allowed");
        QTest::addColumn<int>("vendor");
        QTest::addColumn<int>("product");
        QTest::addColumn<int>("buttons");
        QTest::addColumn<QString>("name");
        const QString defName = JoystickIdentity().name;
        QTest::newRow("empty object") << QByteArray(R"({"version":1})") << true << 0x046d << 0xc214 << 12 << defName;
        QTest::newRow("allowed not a bool") << QByteArray(R"({"version":1,"allowed":"no"})") << true << 0x046d << 0xc214 << 12 << defName;
        QTest::newRow("allowed false") << QByteArray(R"({"version":1,"allowed":false})") << false << 0x046d << 0xc214 << 12 << defName;
        QTest::newRow("vendor too big") << QByteArray(R"({"version":1,"identity":{"vendor":70000}})") << true << 0x046d << 0xc214 << 12 << defName;
        QTest::newRow("vendor negative") << QByteArray(R"({"version":1,"identity":{"vendor":-1}})") << true << 0x046d << 0xc214 << 12 << defName;
        QTest::newRow("vendor fractional") << QByteArray(R"({"version":1,"identity":{"vendor":4.5}})") << true << 0x046d << 0xc214 << 12 << defName;
        QTest::newRow("vendor a string") << QByteArray(R"({"version":1,"identity":{"vendor":"046d"}})") << true << 0x046d << 0xc214 << 12 << defName;
        QTest::newRow("vendor max") << QByteArray(R"({"version":1,"identity":{"vendor":65535,"product":0}})") << true << 0xffff << 0 << 12 << defName;
        QTest::newRow("buttons too many") << QByteArray(R"({"version":1,"identity":{"buttons":99}})") << true << 0x046d << 0xc214 << 12 << defName;
        QTest::newRow("buttons zero") << QByteArray(R"({"version":1,"identity":{"buttons":0}})") << true << 0x046d << 0xc214 << 1 << defName;
        QTest::newRow("name blank") << QByteArray(R"({"version":1,"identity":{"name":"   "}})") << true << 0x046d << 0xc214 << 12 << defName;
        QTest::newRow("name a number") << QByteArray(R"({"version":1,"identity":{"name":5}})") << true << 0x046d << 0xc214 << 12 << defName;
        QTest::newRow("identity not an object") << QByteArray(R"({"version":1,"identity":7})") << true << 0x046d << 0xc214 << 12 << defName;
    }
    void badValuesTakeTheDefaultOrAreClamped()
    {
        QFETCH(QByteArray, json);
        QFETCH(bool, allowed);
        QFETCH(int, vendor);
        QFETCH(int, product);
        QFETCH(int, buttons);
        QFETCH(QString, name);
        JoystickSettings s;
        QString err;
        QVERIFY2(JoystickSettings::fromJson(json, &s, &err), qPrintable(err));
        QCOMPARE(s.allowed, allowed);
        QCOMPARE(int(s.identity.vendor), vendor);
        QCOMPARE(int(s.identity.product), product);
        QCOMPARE(s.identity.buttons, buttons);
        QCOMPARE(s.identity.name, name);
    }

    void aLongNameIsCutOnLoad()
    {
        JoystickSettings s;
        const QByteArray json = "{\"version\":1,\"identity\":{\"name\":\"" + QByteArray(300, 'x') + "\"}}";
        QVERIFY(JoystickSettings::fromJson(json, &s));
        QCOMPARE(s.identity.name.toUtf8().size(), JoystickIdentity::MaxNameBytes);
    }

    void aBadFileKeepsTheDefaultsAndSaysWhy()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("joystick.json"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{oops");
        f.close();
        JoystickSettings s;
        s.allowed = false;
        QString err;
        QVERIFY(!JoystickSettings::load(path, &s, &err));
        QVERIFY(!err.isEmpty());
        QCOMPARE(s, JoystickSettings());
    }

    void whatIsWrittenIsAlwaysSanitised()
    {
        JoystickSettings s;
        s.identity.name = QStringLiteral("   ");
        s.identity.buttons = 500;
        JoystickSettings back;
        QVERIFY(JoystickSettings::fromJson(s.toJson(), &back));
        QVERIFY(s.toJson().contains(QByteArray("\"buttons\": 32")));
        QVERIFY(s.toJson().contains(JoystickIdentity().name.toUtf8()));
    }

    void theFileIsReadableByHumans()
    {
        const QByteArray j = JoystickSettings().toJson();
        QVERIFY(j.contains("\"allowed\": true"));
        QVERIFY(j.contains("\"vendor\": 1133")); // 0x046d
        QVERIFY(j.contains("\"version\": 1"));
    }
};

QTEST_GUILESS_MAIN(TstJoystickSettings)
#include "tst_joysticksettings.moc"
