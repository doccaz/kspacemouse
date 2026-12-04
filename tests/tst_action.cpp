// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// What a button can do on the desktop: press a key combination or click, as a tap or while held.
#include "action.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTest>
#include <linux/input-event-codes.h>

class TstAction : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void namesMapToPhysicalKeys_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("code");
        QTest::newRow("ctrl") << "ctrl" << int(KEY_LEFTCTRL);
        QTest::newRow("shift") << "shift" << int(KEY_LEFTSHIFT);
        QTest::newRow("alt") << "alt" << int(KEY_LEFTALT);
        QTest::newRow("meta") << "meta" << int(KEY_LEFTMETA);
        QTest::newRow("a") << "a" << int(KEY_A);
        QTest::newRow("z") << "z" << int(KEY_Z);
        QTest::newRow("0") << "0" << int(KEY_0);
        QTest::newRow("9") << "9" << int(KEY_9);
        QTest::newRow("f1") << "f1" << int(KEY_F1);
        QTest::newRow("f12") << "f12" << int(KEY_F12);
        QTest::newRow("f24") << "f24" << int(KEY_F24);
        QTest::newRow("enter") << "enter" << int(KEY_ENTER);
        QTest::newRow("esc") << "esc" << int(KEY_ESC);
        QTest::newRow("tab") << "tab" << int(KEY_TAB);
        QTest::newRow("space") << "space" << int(KEY_SPACE);
        QTest::newRow("backspace") << "backspace" << int(KEY_BACKSPACE);
        QTest::newRow("delete") << "delete" << int(KEY_DELETE);
        QTest::newRow("home") << "home" << int(KEY_HOME);
        QTest::newRow("pageup") << "pageup" << int(KEY_PAGEUP);
        QTest::newRow("pagedown") << "pagedown" << int(KEY_PAGEDOWN);
        QTest::newRow("up") << "up" << int(KEY_UP);
        QTest::newRow("right") << "right" << int(KEY_RIGHT);
        QTest::newRow("minus") << "minus" << int(KEY_MINUS);
        QTest::newRow("equal") << "equal" << int(KEY_EQUAL);
        QTest::newRow("slash") << "slash" << int(KEY_SLASH);
        QTest::newRow("grave") << "grave" << int(KEY_GRAVE);
    }
    void namesMapToPhysicalKeys()
    {
        QFETCH(QString, name);
        QFETCH(int, code);
        QCOMPARE(KeyNames::codeFor(name), code);
        QCOMPARE(KeyNames::nameFor(code), name); // and back
    }

    void unknownNamesAreRefusedAndCaseDoesNotMatter()
    {
        QCOMPARE(KeyNames::codeFor(QStringLiteral("Ctrl")), int(KEY_LEFTCTRL));
        QCOMPARE(KeyNames::codeFor(QStringLiteral(" Z ")), int(KEY_Z));
        QCOMPARE(KeyNames::codeFor(QStringLiteral("banana")), 0);
        QCOMPARE(KeyNames::codeFor(QString()), 0);
        QCOMPARE(KeyNames::codeFor(QStringLiteral("f25")), 0);
        QCOMPARE(KeyNames::nameFor(99999), QString());
    }

    void everyNameInTheTableRoundTripsAndCodesAreUnique()
    {
        QSet<int> codes;
        const QStringList names = KeyNames::allNames();
        QVERIFY(names.size() > 80);
        for (const QString &n : names) {
            const int c = KeyNames::codeFor(n);
            QVERIFY2(c > 0, qPrintable(n));
            QVERIFY2(!codes.contains(c), qPrintable(n));
            codes.insert(c);
            QCOMPARE(KeyNames::nameFor(c), n);
        }
    }

    void aKeyComboParsesFromJson()
    {
        const auto a = Action::fromJson(QJsonDocument::fromJson("{\"type\":\"keys\",\"keys\":[\"ctrl\",\"shift\",\"z\"]}").object());
        QVERIFY(a);
        QCOMPARE(a->type, Action::Keys);
        QCOMPARE(a->keys, (QList<int>{KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_Z}));
        QVERIFY(!a->hold);
        const auto h = Action::fromJson(QJsonDocument::fromJson("{\"type\":\"keys\",\"keys\":[\"space\"],\"hold\":true}").object());
        QVERIFY(h && h->hold);
    }

    void aClickParsesFromJson()
    {
        const auto a = Action::fromJson(QJsonDocument::fromJson("{\"type\":\"click\",\"button\":\"middle\"}").object());
        QVERIFY(a);
        QCOMPARE(a->type, Action::Click);
        QCOMPARE(a->mouseButton, int(BTN_MIDDLE));
        QVERIFY(!a->hold);
        QCOMPARE(Action::fromJson(QJsonDocument::fromJson("{\"type\":\"click\",\"button\":\"left\",\"hold\":true}").object())->mouseButton, int(BTN_LEFT));
        QCOMPARE(Action::fromJson(QJsonDocument::fromJson("{\"type\":\"click\",\"button\":\"right\"}").object())->mouseButton, int(BTN_RIGHT));
    }

    void badActionsAreRefused_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::newRow("empty") << QByteArray("{}");
        QTest::newRow("unknown type") << QByteArray("{\"type\":\"explode\"}");
        QTest::newRow("type not a string") << QByteArray("{\"type\":5}");
        QTest::newRow("no keys") << QByteArray("{\"type\":\"keys\",\"keys\":[]}");
        QTest::newRow("keys missing") << QByteArray("{\"type\":\"keys\"}");
        QTest::newRow("keys not an array") << QByteArray("{\"type\":\"keys\",\"keys\":\"ctrl\"}");
        QTest::newRow("unknown key") << QByteArray("{\"type\":\"keys\",\"keys\":[\"ctrl\",\"banana\"]}");
        QTest::newRow("a key that is not a string") << QByteArray("{\"type\":\"keys\",\"keys\":[\"ctrl\",7]}");
        QTest::newRow("too many keys") << QByteArray("{\"type\":\"keys\",\"keys\":[\"a\",\"b\",\"c\",\"d\",\"e\",\"f\",\"g\"]}");
        QTest::newRow("the same key twice") << QByteArray("{\"type\":\"keys\",\"keys\":[\"ctrl\",\"ctrl\"]}");
        QTest::newRow("unknown mouse button") << QByteArray("{\"type\":\"click\",\"button\":\"side\"}");
        QTest::newRow("no mouse button") << QByteArray("{\"type\":\"click\"}");
        QTest::newRow("hold is not a bool") << QByteArray("{\"type\":\"keys\",\"keys\":[\"a\"],\"hold\":\"yes\"}");
    }
    void badActionsAreRefused()
    {
        QFETCH(QByteArray, json);
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson(json).object()));
    }

    void anActionRoundTripsThroughJson()
    {
        Action a;
        a.type = Action::Keys;
        a.keys = {KEY_LEFTCTRL, KEY_Z};
        a.hold = true;
        const auto back = Action::fromJson(a.toJson());
        QVERIFY(back);
        QVERIFY(*back == a);
        QCOMPARE(a.toJson().value(QStringLiteral("keys")).toArray(), (QJsonArray{QStringLiteral("ctrl"), QStringLiteral("z")}));
        Action c;
        c.type = Action::Click;
        c.mouseButton = BTN_RIGHT;
        QVERIFY(*Action::fromJson(c.toJson()) == c);
        QCOMPARE(c.toJson().value(QStringLiteral("button")).toString(), QStringLiteral("right"));
    }

    void aReadableSummary()
    {
        Action a;
        a.type = Action::Keys;
        a.keys = {KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_Z};
        QCOMPARE(a.summary(), QStringLiteral("Ctrl+Shift+Z"));
        a.hold = true;
        QCOMPARE(a.summary(), QStringLiteral("Hold Ctrl+Shift+Z"));
        Action c;
        c.type = Action::Click;
        c.mouseButton = BTN_MIDDLE;
        QCOMPARE(c.summary(), QStringLiteral("Middle click"));
    }

    // ---- typing a combination as text ("ctrl+shift+z") ----
    void keyTextParsesToAKeyCombo()
    {
        const auto a = Action::fromKeyText(QStringLiteral("ctrl+shift+z"), false);
        QVERIFY(a);
        QCOMPARE(a->type, Action::Keys);
        QCOMPARE(a->keys, (QList<int>{KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_Z}));
        QVERIFY(!a->hold);
        QVERIFY(Action::fromKeyText(QStringLiteral("space"), true)->hold);
        QCOMPARE(Action::fromKeyText(QStringLiteral("  Ctrl + Z "), false)->keys, (QList<int>{KEY_LEFTCTRL, KEY_Z})); // case and spaces do not matter
        QCOMPARE(Action::fromKeyText(QStringLiteral("f5"), false)->keys, QList<int>{KEY_F5});
    }

    void keyTextProblemsAreExplained_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("mention");
        QTest::newRow("empty") << "" << "combination";
        QTest::newRow("only spaces") << "   " << "combination";
        QTest::newRow("unknown key") << "ctrl+banana" << "banana";
        QTest::newRow("empty part") << "ctrl++z" << "joined";
        QTest::newRow("leading plus") << "+z" << "joined";
        QTest::newRow("trailing plus") << "ctrl+" << "joined";
        QTest::newRow("same key twice") << "ctrl+ctrl" << "ctrl";
        QTest::newRow("too many keys") << "a+b+c+d+e+f+g" << "6";
        QTest::newRow("just a plus") << "+" << "joined";
    }
    void keyTextProblemsAreExplained()
    {
        QFETCH(QString, text);
        QFETCH(QString, mention);
        QVERIFY(!Action::fromKeyText(text, false));
        const QString why = Action::keyTextProblem(text);
        QVERIFY2(!why.isEmpty(), "a bad text must come with a reason");
        if (!mention.isEmpty()) QVERIFY2(why.contains(mention, Qt::CaseInsensitive), qPrintable(why));
    }

    void validKeyTextHasNoProblem()
    {
        QVERIFY(Action::keyTextProblem(QStringLiteral("ctrl+shift+z")).isEmpty());
        QVERIFY(Action::keyTextProblem(QStringLiteral("f12")).isEmpty());
    }

    void aKeyComboCanBeShownAsTextAndReadBack()
    {
        const auto a = Action::fromKeyText(QStringLiteral("ctrl+alt+delete"), false);
        QCOMPARE(a->keyText(), QStringLiteral("ctrl+alt+delete"));
        QCOMPARE(Action::fromKeyText(a->keyText(), false)->keys, a->keys);
        Action click;
        click.type = Action::Click;
        click.mouseButton = BTN_LEFT;
        QCOMPARE(click.keyText(), QString()); // only key combos have key text
    }

    // ---- which action each button runs ----
    void actionsAreKeptPerButtonAndValidated()
    {
        ActionBindings b;
        QVERIFY(b.isEmpty());
        Action undo;
        undo.type = Action::Keys;
        undo.keys = {KEY_LEFTCTRL, KEY_Z};
        QVERIFY(b.set(1, undo));
        QVERIFY(!b.set(1, undo));                    // same again: no change
        QVERIFY(b.get(1) && *b.get(1) == undo);
        QVERIFY(!b.get(0));
        QVERIFY(!b.set(-1, undo));
        QVERIFY(!b.set(ActionBindings::maxButtons(), undo));
        Action empty; // a key action without keys is not an action
        empty.type = Action::Keys;
        QVERIFY(!b.set(2, empty));
        QVERIFY(b.clear(1));
        QVERIFY(!b.clear(1));
        QVERIFY(b.isEmpty());
    }

    void bindingsRoundTripAndTolerateJunk()
    {
        ActionBindings b;
        Action a;
        a.type = Action::Keys;
        a.keys = {KEY_F5};
        b.set(0, a);
        Action c;
        c.type = Action::Click;
        c.mouseButton = BTN_LEFT;
        c.hold = true;
        b.set(3, c);
        QVERIFY(ActionBindings::fromJson(b.toJson()) == b);
        const auto messy = QJsonDocument::fromJson("{\"0\":{\"type\":\"keys\",\"keys\":[\"f5\"]},\"x\":{\"type\":\"keys\",\"keys\":[\"a\"]},"
                                                   "\"1\":5,\"2\":{\"type\":\"nope\"},\"-1\":{\"type\":\"keys\",\"keys\":[\"a\"]},\"99999\":{\"type\":\"keys\",\"keys\":[\"a\"]}}").object();
        const ActionBindings got = ActionBindings::fromJson(messy);
        QVERIFY(got.get(0));
        QVERIFY(!got.get(1) && !got.get(2));
        QCOMPARE(got.toJson().keys(), QStringList{QStringLiteral("0")});
    }

    // ---- what a profile can say about a button: an action, or explicitly nothing ----
    void aProfileCanOverrideWithAnActionOrWithNothing()
    {
        ButtonOverrides o;
        QVERIFY(o.isEmpty());
        Action undo = *Action::fromKeyText(QStringLiteral("ctrl+z"), false);
        QVERIFY(o.setAction(0, undo));
        QVERIFY(o.setNothing(1));
        QVERIFY(!o.setAction(0, undo));   // same again
        QVERIFY(!o.setNothing(1));
        QVERIFY(o.get(0) && !o.get(0)->nothing && o.get(0)->action == undo);
        QVERIFY(o.get(1) && o.get(1)->nothing);
        QVERIFY(!o.get(2));               // no say: the global action applies
        QVERIFY(o.setNothing(0));         // replaced
        QVERIFY(o.get(0)->nothing);
        QVERIFY(o.clear(0));
        QVERIFY(!o.clear(0));
        QVERIFY(!o.get(0));
    }

    void overridesAreValidated()
    {
        ButtonOverrides o;
        Action empty;
        empty.type = Action::Keys;
        QVERIFY(!o.setAction(0, empty));
        QVERIFY(!o.setAction(-1, *Action::fromKeyText(QStringLiteral("a"), false)));
        QVERIFY(!o.setNothing(ActionBindings::maxButtons()));
        QVERIFY(o.isEmpty());
    }

    void overridesRoundTripThroughJsonAndTolerateJunk()
    {
        ButtonOverrides o;
        o.setAction(0, *Action::fromKeyText(QStringLiteral("shift+space"), true));
        o.setNothing(3);
        QVERIFY(ButtonOverrides::fromJson(o.toJson()) == o);
        QCOMPARE(o.toJson().value(QStringLiteral("3")).toObject().value(QStringLiteral("type")).toString(), QStringLiteral("none"));
        const auto messy = QJsonDocument::fromJson("{\"0\":{\"type\":\"none\"},\"1\":{\"type\":\"keys\",\"keys\":[\"nope\"]},\"x\":{\"type\":\"none\"},"
                                                   "\"2\":5,\"-1\":{\"type\":\"none\"},\"99999\":{\"type\":\"none\"}}").object();
        const ButtonOverrides got = ButtonOverrides::fromJson(messy);
        QVERIFY(got.get(0) && got.get(0)->nothing);
        QVERIFY(!got.get(1) && !got.get(2));
        QCOMPARE(got.toJson().keys(), QStringList{QStringLiteral("0")});
    }
};

QTEST_GUILESS_MAIN(TstAction)
#include "tst_action.moc"
