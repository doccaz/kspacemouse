// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "radialgeometry.h"

#include <QTest>
#include <cmath>

using namespace Radial;

class TstRadialGeometry : public QObject
{
    Q_OBJECT
    // A point at \a degrees clockwise from North (straight up on the screen), \a r from the centre.
    static void at(double degrees, double r, double &x, double &y)
    {
        const double a = degrees * M_PI / 180.0;
        x = r * std::sin(a);
        y = r * std::cos(a);
    }
private Q_SLOTS:
    void theCentreIsNoSlice()
    {
        QCOMPARE(sliceAt(0, 0, 8, 0.2), -1);
        QCOMPARE(sliceAt(0.1, -0.1, 8, 0.2), -1);
        QCOMPARE(sliceAt(0.2, 0, 8, 0.2) >= 0, true); // on the edge counts as outside, as the driver's "under CenterRadius" does
    }

    void eightSlotsRunClockwiseFromNorth_data()
    {
        QTest::addColumn<double>("degrees");
        QTest::addColumn<int>("slice");
        const char *names[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
        for (int i = 0; i < 8; ++i) {
            QTest::newRow(names[i]) << i * 45.0 << i;
            QTest::newRow(qPrintable(QStringLiteral("%1 +20").arg(QLatin1String(names[i])))) << i * 45.0 + 20 << i;
            QTest::newRow(qPrintable(QStringLiteral("%1 -20").arg(QLatin1String(names[i])))) << i * 45.0 - 20 << i;
        }
    }
    void eightSlotsRunClockwiseFromNorth()
    {
        QFETCH(double, degrees);
        QFETCH(int, slice);
        double x, y;
        at(degrees, 0.6, x, y);
        QCOMPARE(sliceAt(x, y, 8, 0.2), slice);
    }

    void fourSlotsAreQuadrantsOnTheDiagonals_data()
    {
        QTest::addColumn<double>("degrees");
        QTest::addColumn<int>("slice");
        QTest::newRow("N") << 0.0 << 0;
        QTest::newRow("N edge") << 44.0 << 0;
        QTest::newRow("E edge") << 46.0 << 1;
        QTest::newRow("E") << 90.0 << 1;
        QTest::newRow("S") << 180.0 << 2;
        QTest::newRow("W") << 270.0 << 3;
        QTest::newRow("W edge") << 314.0 << 3;
        QTest::newRow("N via NW") << 316.0 << 0;
        QTest::newRow("negative angle") << -10.0 << 0;
    }
    void fourSlotsAreQuadrantsOnTheDiagonals()
    {
        QFETCH(double, degrees);
        QFETCH(int, slice);
        double x, y;
        at(degrees, 0.6, x, y);
        QCOMPARE(sliceAt(x, y, 4, 0.2), slice);
    }

    void theSliceDoesNotDependOnHowFarOut()
    {
        for (double r : {0.25, 0.5, 0.99, 3.0}) {
            double x, y;
            at(100, r, x, y);
            QCOMPARE(sliceAt(x, y, 8, 0.2), 2);
        }
    }

    void oddInputIsTheCentreAndOddSlotCountsAreRefused()
    {
        QCOMPARE(sliceAt(std::nan(""), 0.5, 8, 0.2), -1);
        QCOMPARE(sliceAt(0.5, INFINITY, 8, 0.2), -1);
        QCOMPARE(sliceAt(0.5, 0.5, 5, 0.2), -1); // only 4 and 8 exist
        QCOMPARE(sliceAt(0.5, 0.5, 0, 0.2), -1);
    }

    // ---- the Selector: hysteresis and the flick ----
    void aSteadyHandKeepsItsSliceNearABoundary()
    {
        Selector s(Config{8, 0.2, 0.9, 0.25});
        double x, y;
        at(0, 0.6, x, y);
        QCOMPARE(s.update(x, y).active, 0);
        at(24, 0.6, x, y); // past the 22.5 degree boundary, but within the margin
        QCOMPARE(s.update(x, y).active, 0);
        at(30, 0.6, x, y); // well past it: moves on
        QCOMPARE(s.update(x, y).active, 1);
        at(21, 0.6, x, y); // back just over the boundary: stays
        QCOMPARE(s.update(x, y).active, 1);
        at(10, 0.6, x, y);
        QCOMPARE(s.update(x, y).active, 0);
    }

    void theMarginWorksAcrossNorthWhereTheAngleWraps()
    {
        Selector s(Config{8, 0.2, 0.9, 0.25});
        double x, y;
        at(0, 0.6, x, y);
        QCOMPARE(s.update(x, y).active, 0);
        at(335, 0.6, x, y); // 25 degrees to the left of North: the pure answer is slice 7, but it is within the margin
        QCOMPARE(s.update(x, y).active, 0);
        at(325, 0.6, x, y);
        QCOMPARE(s.update(x, y).active, 7);
    }

    void withoutHysteresisItIsThePureFunction()
    {
        Selector s(Config{8, 0.2, 0.9, 0.0});
        double x, y;
        at(24, 0.6, x, y);
        QCOMPARE(s.update(x, y).active, 1);
        at(21, 0.6, x, y);
        QCOMPARE(s.update(x, y).active, 0);
    }

    void theCentreHasItsOwnMargin()
    {
        Selector s(Config{8, 0.2, 0.9, 0.25});
        double x, y;
        at(90, 0.5, x, y);
        QCOMPARE(s.update(x, y).active, 2);
        at(90, 0.21, x, y); // just inside the edge: not yet the centre
        QCOMPARE(s.update(x, y).active, 2);
        at(90, 0.12, x, y); // clearly in the middle
        QCOMPARE(s.update(x, y).active, -1);
        at(90, 0.21, x, y); // just outside the edge: not yet a slice
        QCOMPARE(s.update(x, y).active, -1);
        at(90, 0.3, x, y);
        QCOMPARE(s.update(x, y).active, 2);
    }

    void aFlickPastTheEdgePicksTheSliceOnce()
    {
        Selector s(Config{8, 0.2, 0.9, 0.25});
        double x, y;
        at(180, 0.5, x, y);
        QVERIFY(!s.update(x, y).picked);
        at(180, 0.95, x, y);
        const Result r = s.update(x, y);
        QCOMPARE(r.active, 4);
        QVERIFY(r.picked);
        at(180, 1.0, x, y);
        QVERIFY(!s.update(x, y).picked); // only the moment it crosses
        s.reset();
        at(180, 0.95, x, y);
        QVERIFY(s.update(x, y).picked); // a fresh menu can pick again
    }

    void aFlickNeedsASliceAndTheCentreNeverPicks()
    {
        Selector s(Config{8, 0.2, 0.9, 0.25});
        QVERIFY(!s.update(0, 0).picked);
        // jumping straight from the middle to the rim still names the slice it went to
        double x, y;
        at(270, 1.2, x, y);
        const Result r = s.update(x, y);
        QCOMPARE(r.active, 6);
        QVERIFY(r.picked);
    }

    void backingOffRearmsTheFlick()
    {
        Selector s(Config{8, 0.2, 0.9, 0.25});
        double x, y;
        at(0, 0.95, x, y);
        QVERIFY(s.update(x, y).picked);
        at(0, 0.5, x, y); // came back in
        QVERIFY(!s.update(x, y).picked);
        at(0, 0.95, x, y);
        QVERIFY(s.update(x, y).picked); // out again: a second pick
    }

    void resetForgetsTheSliceAndNonsenseChangesNothing()
    {
        Selector s(Config{8, 0.2, 0.9, 0.25});
        double x, y;
        at(90, 0.5, x, y);
        QCOMPARE(s.update(x, y).active, 2);
        QCOMPARE(s.update(std::nan(""), 0.1).active, 2); // an unusable sample keeps what it had
        const Result inf = s.update(INFINITY, 0); // and never counts as a flick
        QCOMPARE(inf.active, 2);
        QVERIFY(!inf.picked);
        s.reset();
        QCOMPARE(s.active(), -1);
    }

    void configIsHeldInRange()
    {
        const Config c = sanitize(Config{7, -1, 99, 50});
        QCOMPARE(c.slots, 8);
        QVERIFY(c.centerRadius > 0 && c.centerRadius < c.flickRadius);
        QVERIFY(c.flickRadius <= 1.5);
        QVERIFY(c.hysteresis >= 0 && c.hysteresis <= 0.5);
        QCOMPARE(sanitize(Config{4, 0.2, 0.9, 0.1}).slots, 4);
        QCOMPARE(sanitize(Config{4, std::nan(""), std::nan(""), std::nan("")}).slots, 4);
    }
};

QTEST_GUILESS_MAIN(TstRadialGeometry)
#include "tst_radialgeometry.moc"
