// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "joystickmapper.h"

#include <QTest>
#include <cmath>

using namespace Joystick;

class TstJoystickMapper : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void theRangeIsSpacenavds()
    {
        QCOMPARE(Range, 350);
        QCOMPARE(AxisCount, 6);
    }

    void theDefaultCopiesEveryAxis()
    {
        const Axes in{10, -20, 30, -40, 50, -60};
        QCOMPARE(map(Config(), in), in);
    }

    void aFullDeflectionIsTheRangeAndRestIsZero()
    {
        AxisConfig a;
        QCOMPARE(mapAxis(a, 350), 350);
        QCOMPARE(mapAxis(a, -350), -350);
        QCOMPARE(mapAxis(a, 0), 0);
    }

    void readingsPastTheRangeAreClamped()
    {
        AxisConfig a;
        QCOMPARE(mapAxis(a, 9000), 350);
        QCOMPARE(mapAxis(a, -9000), -350);
        QCOMPARE(mapAxis(a, std::numeric_limits<int>::max()), 350);
        QCOMPARE(mapAxis(a, std::numeric_limits<int>::min()), -350);
    }

    void invertFlipsTheSign()
    {
        AxisConfig a;
        a.invert = true;
        QCOMPARE(mapAxis(a, 100), -100);
        QCOMPARE(mapAxis(a, -100), 100);
        QCOMPARE(mapAxis(a, 0), 0);
    }

    void theDeadZoneSwallowsSmallReadingsAndRescalesTheRest_data()
    {
        QTest::addColumn<int>("in");
        QTest::addColumn<int>("out");
        // dead zone 0.2 of 350 = 70
        QTest::newRow("centre") << 0 << 0;
        QTest::newRow("inside") << 69 << 0;
        QTest::newRow("inside negative") << -69 << 0;
        QTest::newRow("on the edge") << 70 << 0;
        QTest::newRow("just past") << 105 << 44;  // (0.3-0.2)/0.8 = 0.125 -> 43.75
        QTest::newRow("just past negative") << -105 << -44;
        QTest::newRow("full") << 350 << 350;
        QTest::newRow("full negative") << -350 << -350;
    }
    void theDeadZoneSwallowsSmallReadingsAndRescalesTheRest()
    {
        QFETCH(int, in);
        QFETCH(int, out);
        AxisConfig a;
        a.deadZone = 0.2;
        QCOMPARE(mapAxis(a, in), out);
    }

    void theCurveBendsTheResponseButKeepsTheEnds_data()
    {
        QTest::addColumn<double>("curve");
        QTest::addColumn<int>("in");
        QTest::addColumn<int>("out");
        QTest::newRow("square, half") << 2.0 << 175 << 88;       // 0.25 * 350 = 87.5
        QTest::newRow("square, half negative") << 2.0 << -175 << -88;
        QTest::newRow("square, full") << 2.0 << 350 << 350;
        QTest::newRow("square root, 0.36") << 0.5 << 126 << 210;  // sqrt(0.36) = 0.6
        QTest::newRow("square root, full") << 0.5 << 350 << 350;
        QTest::newRow("any curve, centre") << 3.0 << 0 << 0;
    }
    void theCurveBendsTheResponseButKeepsTheEnds()
    {
        QFETCH(double, curve);
        QFETCH(int, in);
        QFETCH(int, out);
        AxisConfig a;
        a.curve = curve;
        QCOMPARE(mapAxis(a, in), out);
    }

    void deadZoneInvertAndCurveCombine()
    {
        AxisConfig a;
        a.deadZone = 0.5;
        a.curve = 2.0;
        a.invert = true;
        // 280 / 350 = 0.8; (0.8 - 0.5) / 0.5 = 0.6; squared 0.36 -> 126, then inverted
        QCOMPARE(mapAxis(a, 280), -126);
        QCOMPARE(mapAxis(a, -280), 126);
    }

    void anyOutputCanTakeAnyPuckAxis()
    {
        Config c;
        c.axes[0].source = 3; // ABS_X from the puck's rx
        c.axes[3].source = 0; // ABS_RX from the puck's x
        const Axes out = map(c, Axes{1, 2, 3, 4, 5, 6});
        QCOMPARE(out, (Axes{4, 2, 3, 1, 5, 6}));
    }

    void oneSourceCanFeedTwoOutputs()
    {
        Config c;
        c.axes[1].source = 0;
        c.axes[1].invert = true;
        const Axes out = map(c, Axes{100, 0, 0, 0, 0, 0});
        QCOMPARE(out[0], 100);
        QCOMPARE(out[1], -100);
    }

    void anOutputWithoutASourceStaysAtZero()
    {
        Config c;
        c.axes[2].source = -1;
        QCOMPARE(map(c, Axes{50, 50, 50, 50, 50, 50}), (Axes{50, 50, 0, 50, 50, 50}));
    }

    void settingsEachOutputIsIndependent()
    {
        Config c;
        c.axes[0].invert = true;
        c.axes[1].deadZone = 0.9;
        const Axes out = map(c, Axes{100, 100, 100, 100, 100, 100});
        QCOMPARE(out, (Axes{-100, 0, 100, 100, 100, 100}));
    }

    void sanitizePullsEverythingIntoRange()
    {
        Config c;
        c.axes[0].source = 6;
        c.axes[1].source = -7;
        c.axes[2].deadZone = 5;
        c.axes[3].deadZone = -1;
        c.axes[4].curve = 99;
        c.axes[5].curve = 0;
        const Config s = sanitize(c);
        QCOMPARE(s.axes[0].source, -1);
        QCOMPARE(s.axes[1].source, -1);
        QCOMPARE(s.axes[2].deadZone, 0.9);
        QCOMPARE(s.axes[3].deadZone, 0.0);
        QCOMPARE(s.axes[4].curve, 4.0);
        QCOMPARE(s.axes[5].curve, 0.25);
    }

    void sanitizeKeepsValidValues()
    {
        Config c;
        c.axes[0].source = 5;
        c.axes[0].invert = true;
        c.axes[0].deadZone = 0.3;
        c.axes[0].curve = 1.5;
        const Config s = sanitize(c);
        QCOMPARE(s.axes[0].source, 5);
        QVERIFY(s.axes[0].invert);
        QCOMPARE(s.axes[0].deadZone, 0.3);
        QCOMPARE(s.axes[0].curve, 1.5);
        QCOMPARE(s.axes[1].source, 1);
    }

    void sanitizeReplacesNotANumberWithTheDefault()
    {
        Config c;
        c.axes[0].deadZone = std::nan("");
        c.axes[0].curve = std::nan("");
        const Config s = sanitize(c);
        QCOMPARE(s.axes[0].deadZone, 0.0);
        QCOMPARE(s.axes[0].curve, 1.0);
    }

    void outputsNeverLeaveTheRange()
    {
        AxisConfig a;
        a.curve = 0.25;
        for (int in = -400; in <= 400; ++in) {
            const int v = mapAxis(a, in);
            QVERIFY(v >= -Range && v <= Range);
        }
    }

    void theResponseNeverGoesDownAsTheStickMovesOut()
    {
        AxisConfig a;
        a.deadZone = 0.15;
        a.curve = 1.7;
        int prev = mapAxis(a, 0);
        for (int in = 1; in <= 350; ++in) {
            const int v = mapAxis(a, in);
            QVERIFY2(v >= prev, qPrintable(QString::number(in)));
            prev = v;
        }
    }

    void theResponseIsSymmetric()
    {
        AxisConfig a;
        a.deadZone = 0.1;
        a.curve = 1.3;
        for (int in = 0; in <= 350; ++in)
            QCOMPARE(mapAxis(a, -in), -mapAxis(a, in));
    }
};

QTEST_GUILESS_MAIN(TstJoystickMapper)
#include "tst_joystickmapper.moc"
