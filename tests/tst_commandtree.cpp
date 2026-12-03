// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// The command lists web CAD programs hand to the driver (Onshape registers about 160 of them, in three contexts).
#include "commandtree.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

static QJsonObject node(const QString &id, const QString &label, int type, const QJsonArray &children = {}, const QString &desc = QString())
{
    QJsonObject o{{QStringLiteral("id"), id}, {QStringLiteral("label"), label}, {QStringLiteral("type"), type}};
    if (!children.isEmpty()) o.insert(QStringLiteral("nodes"), children);
    if (!desc.isNull()) o.insert(QStringLiteral("description"), desc);
    return o;
}
/// A category (type 0) holding one group (type 1) of commands (type 2), shaped like Onshape's tree.
static QJsonObject category(const QString &name, const QList<QPair<QString, QString>> &cmds, bool prefixed)
{
    QJsonArray commands;
    for (const auto &c : cmds) commands.append(node(prefixed ? name + QLatin1Char('-') + c.first : c.first, c.second, 2, {}, QString()));
    return node(name, name, 0, QJsonArray{node(QStringLiteral("Action_Id_") + name, QStringLiteral("Commands"), 1, commands)});
}
static QJsonObject onshapeLike(bool prefixed, const QString &activeSet = QStringLiteral("Part Studio"))
{
    return QJsonObject{{QStringLiteral("activeSet"), activeSet},
                       {QStringLiteral("tree"), QJsonObject{{QStringLiteral("nodes"), QJsonArray{
                            category(QStringLiteral("Sketch"), {{QStringLiteral("extrude"), QStringLiteral("Extrude")}, {QStringLiteral("LINESEGMENT"), QStringLiteral("Line")}}, prefixed),
                            category(QStringLiteral("Part Studio"), {{QStringLiteral("extrude"), QStringLiteral("Extrude")}, {QStringLiteral("fillet"), QStringLiteral("Fillet")}}, prefixed),
                            node(QStringLiteral("Default"), QStringLiteral("Default"), 0)}}}}};
}

static CommandRef ref(const char *cat, const char *id) { return {QString::fromLatin1(cat), QString::fromLatin1(id)}; }

class TstCommandTree : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void readsCategoriesAndTheirCommandsInOrder()
    {
        CommandTree t;
        QVERIFY(t.isEmpty());
        QVERIFY(t.apply(onshapeLike(true)));
        QVERIFY(!t.isEmpty());
        QCOMPARE(t.activeSet(), QStringLiteral("Part Studio"));
        const auto cats = t.categories();
        QCOMPARE(cats.size(), 3);
        QCOMPARE(cats.at(0).name, QStringLiteral("Sketch"));
        QCOMPARE(cats.at(1).name, QStringLiteral("Part Studio"));
        QCOMPARE(cats.at(2).name, QStringLiteral("Default"));
        QCOMPARE(cats.at(2).commands.size(), 0);
        QCOMPARE(cats.at(0).commands.size(), 2);
        QCOMPARE(cats.at(0).commands.at(0).label, QStringLiteral("Extrude"));
        QCOMPARE(cats.at(0).commands.at(1).label, QStringLiteral("Line"));
        QCOMPARE(cats.at(1).commands.at(1).label, QStringLiteral("Fillet"));
    }

    void aCommandsBaseIdDoesNotDependOnWhetherThePageAddedTheCategoryPrefix()
    {
        CommandTree plain, prefixed;
        plain.apply(onshapeLike(false, QStringLiteral("Default")));
        prefixed.apply(onshapeLike(true));
        QCOMPARE(plain.categories().at(0).commands.at(0).id, QStringLiteral("extrude"));
        QCOMPARE(prefixed.categories().at(0).commands.at(0).id, QStringLiteral("Sketch-extrude"));
        QCOMPARE(plain.categories().at(0).commands.at(0).baseId, QStringLiteral("extrude"));
        QCOMPARE(prefixed.categories().at(0).commands.at(0).baseId, QStringLiteral("extrude"));
        // the same base id lives in two categories without clashing
        QCOMPARE(prefixed.categories().at(1).commands.at(0).baseId, QStringLiteral("extrude"));
        QCOMPARE(prefixed.categories().at(1).commands.at(0).id, QStringLiteral("Part Studio-extrude"));
    }

    void findsACommandByCategoryAndBaseIdAndReturnsTheIdTheCurrentTreeUses()
    {
        CommandTree t;
        t.apply(onshapeLike(false, QStringLiteral("Default")));
        QCOMPARE(t.find(QStringLiteral("Sketch"), QStringLiteral("extrude"))->id, QStringLiteral("extrude"));
        t.apply(onshapeLike(true)); // the page re-sends the tree with prefixed ids
        const Command *c = t.find(QStringLiteral("Sketch"), QStringLiteral("extrude"));
        QVERIFY(c);
        QCOMPARE(c->id, QStringLiteral("Sketch-extrude"));
        QCOMPARE(t.find(QStringLiteral("Part Studio"), QStringLiteral("extrude"))->id, QStringLiteral("Part Studio-extrude"));
        QVERIFY(!t.find(QStringLiteral("Sketch"), QStringLiteral("fillet")));      // that one is in another category
        QVERIFY(!t.find(QStringLiteral("Nowhere"), QStringLiteral("extrude")));
        QVERIFY(!t.find(QStringLiteral("Sketch"), QString()));
    }

    void anActiveSetAloneKeepsTheTree()
    {
        CommandTree t;
        t.apply(onshapeLike(true));
        QVERIFY(t.apply(QJsonObject{{QStringLiteral("activeSet"), QStringLiteral("Sketch")}}));
        QCOMPARE(t.activeSet(), QStringLiteral("Sketch"));
        QCOMPARE(t.categories().size(), 3);
        QVERIFY(!t.apply(QJsonObject{{QStringLiteral("activeSet"), QStringLiteral("Sketch")}})); // nothing changed
    }

    void aNewTreeReplacesTheOldOne()
    {
        CommandTree t;
        t.apply(onshapeLike(true));
        QVERIFY(t.apply(QJsonObject{{QStringLiteral("tree"), QJsonObject{{QStringLiteral("nodes"), QJsonArray{category(QStringLiteral("Assembly"), {{QStringLiteral("mate"), QStringLiteral("Mate")}}, true)}}}}}));
        QCOMPARE(t.categories().size(), 1);
        QCOMPARE(t.categories().at(0).name, QStringLiteral("Assembly"));
        QCOMPARE(t.activeSet(), QStringLiteral("Part Studio")); // untouched: it was not in the message
        QVERIFY(!t.apply(QJsonObject{{QStringLiteral("tree"), QJsonObject{{QStringLiteral("nodes"), QJsonArray{category(QStringLiteral("Assembly"), {{QStringLiteral("mate"), QStringLiteral("Mate")}}, true)}}}}})); // identical
    }

    void nestedGroupsAreFlattenedIntoTheirCategory()
    {
        const QJsonObject deep = node(QStringLiteral("Sketch"), QStringLiteral("Sketch"), 0,
                                      QJsonArray{node(QStringLiteral("g1"), QStringLiteral("Draw"), 1, QJsonArray{node(QStringLiteral("g2"), QStringLiteral("Curves"), 1, QJsonArray{node(QStringLiteral("Sketch-arc"), QStringLiteral("Arc"), 2)})}),
                                                 node(QStringLiteral("Sketch-line"), QStringLiteral("Line"), 2)});
        CommandTree t;
        t.apply(QJsonObject{{QStringLiteral("tree"), QJsonObject{{QStringLiteral("nodes"), QJsonArray{deep}}}}});
        QCOMPARE(t.categories().at(0).commands.size(), 2);
        QCOMPARE(t.categories().at(0).commands.at(0).baseId, QStringLiteral("arc"));
        QCOMPARE(t.categories().at(0).commands.at(1).baseId, QStringLiteral("line"));
    }

    void junkIsIgnoredNotFatal_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::newRow("empty") << QByteArray("{}");
        QTest::newRow("tree is not an object") << QByteArray("{\"tree\":5}");
        QTest::newRow("nodes is not an array") << QByteArray("{\"tree\":{\"nodes\":\"x\"}}");
        QTest::newRow("activeSet is not a string") << QByteArray("{\"activeSet\":7}");
        QTest::newRow("node without id") << QByteArray("{\"tree\":{\"nodes\":[{\"label\":\"x\",\"type\":0}]}}");
        QTest::newRow("nodes of the wrong kind") << QByteArray("{\"tree\":{\"nodes\":[1,\"a\",null,[2]]}}");
        QTest::newRow("a command without a label") << QByteArray("{\"tree\":{\"nodes\":[{\"id\":\"A\",\"type\":0,\"nodes\":[{\"id\":\"A-x\",\"type\":2}]}]}}");
        QTest::newRow("type is not a number") << QByteArray("{\"tree\":{\"nodes\":[{\"id\":\"A\",\"label\":\"A\",\"type\":\"cat\"}]}}");
    }
    void junkIsIgnoredNotFatal()
    {
        QFETCH(QByteArray, json);
        CommandTree t;
        t.apply(onshapeLike(true));
        const auto before = t.categories().size();
        t.apply(QJsonDocument::fromJson(json).object());
        // nothing crashed; a broken tree does not wipe a good one
        QVERIFY(t.categories().size() == before || json.contains("nodes"));
        for (const auto &c : t.categories())
            for (const auto &cmd : c.commands) QVERIFY(!cmd.id.isEmpty() && !cmd.label.isEmpty());
    }

    void aBrokenTreeDoesNotWipeAGoodOne()
    {
        CommandTree t;
        t.apply(onshapeLike(true));
        t.apply(QJsonObject{{QStringLiteral("tree"), QJsonObject{{QStringLiteral("nodes"), QStringLiteral("x")}}}});
        QCOMPARE(t.categories().size(), 3);
    }

    void aTreeOfNothingButJunkDoesNotWipeAGoodOneButAnEmptyListDoes()
    {
        CommandTree t;
        t.apply(onshapeLike(true));
        t.apply(QJsonObject{{QStringLiteral("tree"), QJsonObject{{QStringLiteral("nodes"), QJsonArray{1, QStringLiteral("a"), QJsonObject{{QStringLiteral("id"), QStringLiteral("x")}}}}}}});
        QCOMPARE(t.categories().size(), 3);
        QVERIFY(t.apply(QJsonObject{{QStringLiteral("tree"), QJsonObject{{QStringLiteral("nodes"), QJsonArray{}}}}})); // a page that really has no commands
        QVERIFY(t.isEmpty());
    }

    void sizesAreLimited()
    {
        QJsonArray many;
        for (int i = 0; i < 6000; ++i) many.append(node(QStringLiteral("C-%1").arg(i), QStringLiteral("Command %1").arg(i), 2));
        CommandTree t;
        t.apply(QJsonObject{{QStringLiteral("tree"), QJsonObject{{QStringLiteral("nodes"), QJsonArray{node(QStringLiteral("C"), QStringLiteral("C"), 0, many)}}}}});
        QVERIFY(t.categories().at(0).commands.size() <= CommandTree::maxCommands());
        QJsonArray cats;
        for (int i = 0; i < 200; ++i) cats.append(node(QStringLiteral("Cat%1").arg(i), QStringLiteral("Cat%1").arg(i), 0));
        CommandTree u;
        u.apply(QJsonObject{{QStringLiteral("tree"), QJsonObject{{QStringLiteral("nodes"), cats}}}});
        QVERIFY(u.categories().size() <= CommandTree::maxCategories());
        const QString longText(5000, QLatin1Char('x'));
        CommandTree v;
        v.apply(QJsonObject{{QStringLiteral("tree"), QJsonObject{{QStringLiteral("nodes"), QJsonArray{node(QStringLiteral("A"), QStringLiteral("A"), 0, QJsonArray{node(QStringLiteral("A-x"), longText, 2, {}, longText)})}}}}});
        QVERIFY(v.categories().at(0).commands.isEmpty() || v.categories().at(0).commands.at(0).label.size() <= 200);
    }

    void duplicateIdsInACategoryKeepTheFirst()
    {
        CommandTree t;
        t.apply(QJsonObject{{QStringLiteral("tree"), QJsonObject{{QStringLiteral("nodes"), QJsonArray{node(QStringLiteral("A"), QStringLiteral("A"), 0,
            QJsonArray{node(QStringLiteral("A-x"), QStringLiteral("First"), 2), node(QStringLiteral("A-x"), QStringLiteral("Second"), 2)})}}}}});
        QCOMPARE(t.categories().at(0).commands.size(), 1);
        QCOMPARE(t.categories().at(0).commands.at(0).label, QStringLiteral("First"));
    }

    // ---- which command each button runs ----
    void bindingsAreLookedUpByApplicationContextAndButton()
    {
        ButtonBindings b;
        QVERIFY(b.isEmpty());
        QVERIFY(b.set(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0, ref("Part Studio", "extrude")));
        QVERIFY(b.set(QStringLiteral("Onshape"), QStringLiteral("Sketch"), 0, ref("Sketch", "LINESEGMENT")));
        QVERIFY(b.set(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 1, ref("Part Studio", "fillet")));
        QVERIFY(!b.isEmpty());
        QCOMPARE(b.get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0)->baseId, QStringLiteral("extrude"));
        QCOMPARE(b.get(QStringLiteral("Onshape"), QStringLiteral("Sketch"), 0)->baseId, QStringLiteral("LINESEGMENT"));
        QCOMPARE(b.get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 1)->category, QStringLiteral("Part Studio"));
        QVERIFY(!b.get(QStringLiteral("Onshape"), QStringLiteral("Assembly"), 0));
        QVERIFY(!b.get(QStringLiteral("Other app"), QStringLiteral("Part Studio"), 0));
        QVERIFY(!b.get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 2));
        // a binding may use a command from another category than its context
        QVERIFY(b.set(QStringLiteral("Onshape"), QStringLiteral("Sketch"), 1, ref("Part Studio", "extrude")));
        QCOMPARE(b.get(QStringLiteral("Onshape"), QStringLiteral("Sketch"), 1)->category, QStringLiteral("Part Studio"));
    }

    void itKnowsWhichApplicationsHaveAnyBinding()
    {
        ButtonBindings b;
        QVERIFY(!b.hasApplication(QStringLiteral("A")));
        b.set(QStringLiteral("A"), QStringLiteral("S"), 0, ref("S", "x"));
        QVERIFY(b.hasApplication(QStringLiteral("A")));
        QVERIFY(!b.hasApplication(QStringLiteral("B")));
        b.clear(QStringLiteral("A"), QStringLiteral("S"), 0);
        QVERIFY(!b.hasApplication(QStringLiteral("A")));
    }

    void clearingABindingLeavesTheOthersAndTidiesUp()
    {
        ButtonBindings b;
        b.set(QStringLiteral("A"), QStringLiteral("S"), 0, ref("S", "x"));
        b.set(QStringLiteral("A"), QStringLiteral("S"), 1, ref("S", "y"));
        QVERIFY(b.clear(QStringLiteral("A"), QStringLiteral("S"), 0));
        QVERIFY(!b.clear(QStringLiteral("A"), QStringLiteral("S"), 0)); // already gone
        QVERIFY(b.get(QStringLiteral("A"), QStringLiteral("S"), 1));
        QVERIFY(b.clear(QStringLiteral("A"), QStringLiteral("S"), 1));
        QVERIFY(b.isEmpty());
        QVERIFY(b.toJson().isEmpty()); // no empty shells left behind
    }

    void settingTheSameBindingAgainIsNotAChange()
    {
        ButtonBindings b;
        QVERIFY(b.set(QStringLiteral("A"), QStringLiteral("S"), 0, ref("S", "x")));
        QVERIFY(!b.set(QStringLiteral("A"), QStringLiteral("S"), 0, ref("S", "x")));
        QVERIFY(b.set(QStringLiteral("A"), QStringLiteral("S"), 0, ref("S", "z"))); // replaced
        QCOMPARE(b.get(QStringLiteral("A"), QStringLiteral("S"), 0)->baseId, QStringLiteral("z"));
    }

    void badBindingsAreRefused()
    {
        ButtonBindings b;
        QVERIFY(!b.set(QString(), QStringLiteral("S"), 0, ref("S", "x")));              // no application
        QVERIFY(!b.set(QStringLiteral("A"), QString(), 0, ref("S", "x")));              // no context
        QVERIFY(!b.set(QStringLiteral("A"), QStringLiteral("S"), -1, ref("S", "x")));   // no such button
        QVERIFY(!b.set(QStringLiteral("A"), QStringLiteral("S"), 1000, ref("S", "x")));
        QVERIFY(!b.set(QStringLiteral("A"), QStringLiteral("S"), 0, ref("", "x")));     // no command
        QVERIFY(!b.set(QStringLiteral("A"), QStringLiteral("S"), 0, ref("S", "")));
        QVERIFY(!b.set(QStringLiteral("A"), QStringLiteral("S"), 0, CommandRef{QStringLiteral("S"), QString(300, QLatin1Char('x'))}));
        QVERIFY(b.isEmpty());
    }

    void roundTripsThroughJson()
    {
        ButtonBindings b;
        b.set(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0, ref("Part Studio", "extrude"));
        b.set(QStringLiteral("Onshape"), QStringLiteral("Sketch"), 1, ref("Part Studio", "fillet"));
        b.set(QStringLiteral("DRIFT//LOCK"), QStringLiteral("driftlock"), 0, ref("driftlock", "driftlock.pause"));
        const ButtonBindings back = ButtonBindings::fromJson(b.toJson());
        QVERIFY(back == b);
        QCOMPARE(back.get(QStringLiteral("DRIFT//LOCK"), QStringLiteral("driftlock"), 0)->baseId, QStringLiteral("driftlock.pause"));
        const QJsonObject j = b.toJson();
        QCOMPARE(j.value(QStringLiteral("Onshape")).toObject().value(QStringLiteral("Part Studio")).toObject().value(QStringLiteral("0")).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("extrude"));
    }

    void fromJsonKeepsWhatIsGoodAndDropsWhatIsNot()
    {
        const QByteArray text = "{"
            "\"Onshape\":{\"Part Studio\":{\"0\":{\"category\":\"Part Studio\",\"id\":\"extrude\"},"
                          "\"x\":{\"category\":\"a\",\"id\":\"b\"},"      // button is not a number
                          "\"1\":{\"category\":\"a\"},"                       // no id
                          "\"2\":5,"                                             // not an object
                          "\"-1\":{\"category\":\"a\",\"id\":\"b\"},"      // no such button
                          "\"3\":{\"category\":7,\"id\":\"b\"}},"            // wrong type
                          "\"Sketch\":\"nope\"},"                              // context is not an object
            "\"\":{\"S\":{\"0\":{\"category\":\"S\",\"id\":\"x\"}}},"       // no application name
            "\"Broken\":[1,2]}";
        const ButtonBindings b = ButtonBindings::fromJson(QJsonDocument::fromJson(text).object());
        QCOMPARE(b.get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0)->baseId, QStringLiteral("extrude"));
        QVERIFY(!b.get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 1));
        QVERIFY(!b.get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 3));
        QVERIFY(!b.get(QString(), QStringLiteral("S"), 0));
        QCOMPARE(b.toJson().keys(), QStringList{QStringLiteral("Onshape")});
        QVERIFY(ButtonBindings::fromJson(QJsonObject{}).isEmpty());
    }

    void thereIsALimitOnHowManyBindingsAreKept()
    {
        ButtonBindings b;
        int accepted = 0;
        for (int app = 0; app < 100; ++app)
            for (int set = 0; set < 20; ++set)
                for (int btn = 0; btn < 10; ++btn) accepted += b.set(QStringLiteral("app%1").arg(app), QStringLiteral("set%1").arg(set), btn, ref("c", "x"));
        QVERIFY2(accepted <= ButtonBindings::maxBindings(), qPrintable(QString::number(accepted)));
        QVERIFY(accepted > 100); // and not absurdly few
        QVERIFY(!b.set(QStringLiteral("zzz"), QStringLiteral("zzz"), 0, ref("c", "x"))); // full: refused...
        QVERIFY(!b.toJson().contains(QStringLiteral("zzz")));                                    // ...and leaves no empty shell
        // a binding that already exists can always be changed, even when full
        QVERIFY(b.set(QStringLiteral("app0"), QStringLiteral("set0"), 0, ref("c", "changed")));
    }

    void describesItselfForTheUiWithoutImagesOrPageIds()
    {
        CommandTree t;
        t.apply(onshapeLike(true));
        const QJsonObject j = t.toJson();
        QCOMPARE(j.value(QStringLiteral("activeSet")).toString(), QStringLiteral("Part Studio"));
        const auto cats = j.value(QStringLiteral("categories")).toArray();
        QCOMPARE(cats.size(), 3);
        const auto first = cats.at(0).toObject().value(QStringLiteral("commands")).toArray().at(0).toObject();
        QCOMPARE(first.value(QStringLiteral("id")).toString(), QStringLiteral("extrude")); // the base id: what bindings store
        QCOMPARE(first.value(QStringLiteral("label")).toString(), QStringLiteral("Extrude"));
    }
};

QTEST_GUILESS_MAIN(TstCommandTree)
#include "tst_commandtree.moc"
