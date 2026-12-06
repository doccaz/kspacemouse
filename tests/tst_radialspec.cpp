// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// The radial menu editor's two-way conversion between slice specs (plain maps) and a Radial action.
#include "radialspec.h"

#include <QTest>

static QVariantMap spec(const QString &mode, const QString &text = QString(), const QString &label = QString())
{
    return {{QStringLiteral("mode"), mode}, {QStringLiteral("text"), text}, {QStringLiteral("label"), label}};
}
static QVariantMap nothing() { return spec(QStringLiteral("nothing")); }

class TstRadialSpec : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void buildsFourSlicesOfEveryKind()
    {
        QVariantMap click = spec(QStringLiteral("click"));
        click[QStringLiteral("mouse")] = QStringLiteral("right");
        QVariantMap scroll = spec(QStringLiteral("scroll"));
        scroll[QStringLiteral("direction")] = QStringLiteral("up");
        scroll[QStringLiteral("notches")] = 3;
        QString problem = QStringLiteral("stale");
        const auto a = RadialSpec::build({spec(QStringLiteral("keys"), QStringLiteral("ctrl+insert"), QStringLiteral("Copy")), click, scroll, spec(QStringLiteral("run"), QStringLiteral("dolphin"))}, 4, false, &problem);
        QVERIFY(a);
        QVERIFY(problem.isEmpty());
        QCOMPARE(a->type, Action::Radial);
        QCOMPARE(a->radialSlotCount(), 4);
        QCOMPARE(a->slots.at(0).label, QStringLiteral("Copy"));
        QCOMPARE(a->slots.at(0).action->keyText(), QStringLiteral("ctrl+insert"));
        QCOMPARE(a->slots.at(1).action->type, Action::Click);
        QCOMPARE(a->slots.at(2).action->notches, 3);
        QCOMPARE(a->slots.at(3).action->commandText(), QStringLiteral("dolphin"));
        QVERIFY(!a->flick);
    }

    void aMacroSliceAndTheFlickOptionSurvive()
    {
        const auto a = RadialSpec::build({spec(QStringLiteral("macro"), QStringLiteral("ctrl+a; wait 100; ctrl+c"))}, 4, true, nullptr);
        QVERIFY(a);
        QVERIFY(a->flick);
        QCOMPARE(a->slots.at(0).action->macroText(), QStringLiteral("ctrl+a; wait 100; ctrl+c"));
    }

    void eightSlicesStayEightEvenWhenOnlyTheFirstFewAreUsed()
    {
        const auto a = RadialSpec::build({spec(QStringLiteral("keys"), QStringLiteral("a")), nothing(), nothing(), nothing(), nothing(), nothing(), nothing(), nothing()}, 8, false, nullptr);
        QVERIFY(a);
        QCOMPARE(a->radialSlotCount(), 8);
        QVERIFY(a->slots.size() >= 5);
    }

    void fourSlicesTrimTrailingEmptyOnes()
    {
        const auto a = RadialSpec::build({spec(QStringLiteral("keys"), QStringLiteral("a")), nothing(), nothing(), nothing()}, 4, false, nullptr);
        QVERIFY(a);
        QCOMPARE(int(a->slots.size()), 1);
        QCOMPARE(a->radialSlotCount(), 4);
    }

    void aLabelOnAnEmptySliceIsKept()
    {
        const auto a = RadialSpec::build({spec(QStringLiteral("keys"), QStringLiteral("a")), spec(QStringLiteral("nothing"), QString(), QStringLiteral("Soon")), nothing(), nothing()}, 4, false, nullptr);
        QVERIFY(a);
        QCOMPARE(int(a->slots.size()), 2);
        QCOMPARE(a->slots.at(1).label, QStringLiteral("Soon"));
        QVERIFY(!a->slots.at(1).action);
    }

    void problemsNameTheSlice()
    {
        QString problem;
        QVERIFY(!RadialSpec::build({nothing(), spec(QStringLiteral("keys"), QStringLiteral("ctrl+nope"))}, 4, false, &problem));
        QVERIFY(problem.startsWith(QStringLiteral("Slice 2:")));
        QVERIFY(problem.contains(QStringLiteral("nope")));
        QVERIFY(!RadialSpec::build({spec(QStringLiteral("run"), QString())}, 4, false, &problem));
        QVERIFY(problem.startsWith(QStringLiteral("Slice 1:")));
        QVERIFY(!RadialSpec::build({spec(QStringLiteral("macro"), QStringLiteral("frobnicate"))}, 4, false, &problem));
        QVERIFY(!RadialSpec::build({spec(QStringLiteral("teleport"))}, 4, false, &problem));
        QVERIFY(problem.contains(QStringLiteral("Unknown kind")));
        QVariantMap bad = spec(QStringLiteral("scroll"));
        bad[QStringLiteral("direction")] = QStringLiteral("up");
        bad[QStringLiteral("notches")] = 99;
        QVERIFY(!RadialSpec::build({bad}, 4, false, &problem));
        QVariantMap badClick = spec(QStringLiteral("click"));
        badClick[QStringLiteral("mouse")] = QStringLiteral("nope");
        QVERIFY(!RadialSpec::build({badClick}, 4, false, &problem));
        QVERIFY(!RadialSpec::build({spec(QStringLiteral("keys"), QStringLiteral("a"), QString(30, QLatin1Char('x')))}, 4, false, &problem));
        QVERIFY(problem.contains(QStringLiteral("longer")));
    }

    void anEmptyMenuAndOddSliceCountsAreRefused()
    {
        QString problem;
        QVERIFY(!RadialSpec::build({nothing(), nothing()}, 4, false, &problem));
        QVERIFY(problem.contains(QStringLiteral("at least one")));
        QVERIFY(!RadialSpec::build({}, 4, false, &problem));
        QVERIFY(!RadialSpec::build({spec(QStringLiteral("keys"), QStringLiteral("a"))}, 6, false, &problem));
        QVERIFY(problem.contains(QStringLiteral("4 or 8")));
    }

    void slicesBeyondTheChosenCountAreIgnored()
    {
        const auto a = RadialSpec::build({spec(QStringLiteral("keys"), QStringLiteral("a")), nothing(), nothing(), nothing(), spec(QStringLiteral("keys"), QStringLiteral("zzz-invalid"))}, 4, false, nullptr);
        QVERIFY(a); // the fifth is not shown, so a mistake in it is not an error
        QCOMPARE(a->radialSlotCount(), 4);
    }

    void specsGoBackAndForth()
    {
        QVariantMap click = spec(QStringLiteral("click"));
        click[QStringLiteral("mouse")] = QStringLiteral("middle");
        QVariantMap scroll = spec(QStringLiteral("scroll"));
        scroll[QStringLiteral("direction")] = QStringLiteral("left");
        scroll[QStringLiteral("notches")] = 2;
        const auto a = RadialSpec::build({spec(QStringLiteral("keys"), QStringLiteral("shift+insert"), QStringLiteral("Paste")), click, scroll, spec(QStringLiteral("macro"), QStringLiteral("a; b"))}, 4, true, nullptr);
        QVERIFY(a);
        const QVariantList back = RadialSpec::slotSpecs(*a);
        QCOMPARE(back.size(), 4);
        QCOMPARE(back.at(0).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("keys"));
        QCOMPARE(back.at(0).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("shift+insert"));
        QCOMPARE(back.at(0).toMap().value(QStringLiteral("label")).toString(), QStringLiteral("Paste"));
        QCOMPARE(back.at(1).toMap().value(QStringLiteral("mouse")).toString(), QStringLiteral("middle"));
        QCOMPARE(back.at(2).toMap().value(QStringLiteral("direction")).toString(), QStringLiteral("left"));
        QCOMPARE(back.at(2).toMap().value(QStringLiteral("notches")).toInt(), 2);
        QCOMPARE(back.at(3).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("macro"));
        // what the editor shows builds the very same action
        const auto again = RadialSpec::build(back, 4, true, nullptr);
        QVERIFY(again);
        QVERIFY(*again == *a);
        const QVariantMap d = RadialSpec::describe(*a);
        QCOMPARE(d.value(QStringLiteral("slotCount")).toInt(), 4);
        QVERIFY(d.value(QStringLiteral("flick")).toBool());
    }

    void emptyAndRunSlotsShowAsSuch()
    {
        const auto a = RadialSpec::build({spec(QStringLiteral("run"), QStringLiteral("firefox --new-window")), nothing()}, 8, false, nullptr);
        QVERIFY(a);
        const QVariantList back = RadialSpec::slotSpecs(*a);
        QCOMPARE(back.size(), 8);
        QCOMPARE(back.at(0).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("firefox --new-window"));
        QCOMPARE(back.at(7).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("nothing"));
    }

    void nothingForOtherActions()
    {
        Action k = *Action::fromKeyText(QStringLiteral("a"), false);
        QVERIFY(RadialSpec::slotSpecs(k).isEmpty());
        QVERIFY(RadialSpec::describe(k).isEmpty());
    }
};

QTEST_APPLESS_MAIN(TstRadialSpec)
#include "tst_radialspec.moc"
