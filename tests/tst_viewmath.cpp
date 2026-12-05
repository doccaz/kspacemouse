// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "viewmath.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <cmath>

using namespace ViewMath;

static Mat4 fromJson(const QJsonArray &a)
{
    Mat4 m{};
    for (int i = 0; i < 16; ++i) m[size_t(i)] = a.at(i).toDouble();
    return m;
}

class TstViewMath : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    // The oracle: numbers produced by the reference implementation's maths (tests/gen_viewmath_golden.py).
    void matchesTheReferenceNumbers_data()
    {
        QTest::addColumn<QJsonObject>("c");
        QFile f(QStringLiteral(KSM_GOLDEN_FILE));
        QVERIFY2(f.open(QIODevice::ReadOnly), "golden file missing");
        const auto cases = QJsonDocument::fromJson(f.readAll()).array();
        QVERIFY(cases.size() >= 10);
        for (const auto &v : cases) QTest::newRow(qPrintable(v.toObject().value(QStringLiteral("name")).toString())) << v.toObject();
    }
    void matchesTheReferenceNumbers()
    {
        QFETCH(QJsonObject, c);
        const auto mo = c.value(QStringLiteral("motion")).toArray();
        const auto ex = c.value(QStringLiteral("extents")).toArray();
        const Motion m{mo.at(0).toDouble(), mo.at(1).toDouble(), mo.at(2).toDouble(), mo.at(3).toDouble(), mo.at(4).toDouble(), mo.at(5).toDouble()};
        const Extents e{ex.at(0).toDouble(), ex.at(1).toDouble(), ex.at(2).toDouble(), ex.at(3).toDouble(), ex.at(4).toDouble(), ex.at(5).toDouble()};
        const Mat4 got = navigate(fromJson(c.value(QStringLiteral("affine")).toArray()), m, e);
        const Mat4 want = fromJson(c.value(QStringLiteral("expected")).toArray());
        for (size_t i = 0; i < 16; ++i)
            QVERIFY2(std::abs(got[i] - want[i]) < 2e-4 * (1 + std::abs(want[i])), qPrintable(QStringLiteral("element %1: got %2, want %3").arg(i).arg(got[i]).arg(want[i])));
    }

    // Pages disagree on how a view matrix is laid out in its 16 numbers: some keep the translation in elements 12-14,
    // others (the DRIFT//LOCK game) in 3, 7 and 11. The second is the transpose of the first.
    void aTransposedLayoutIsTheSameViewAsTheOtherLayoutsGoldenNumbers_data()
    {
        matchesTheReferenceNumbers_data();
    }
    void aTransposedLayoutIsTheSameViewAsTheOtherLayoutsGoldenNumbers()
    {
        QFETCH(QJsonObject, c);
        const auto mo = c.value(QStringLiteral("motion")).toArray();
        const auto ex = c.value(QStringLiteral("extents")).toArray();
        const Motion m{mo.at(0).toDouble(), mo.at(1).toDouble(), mo.at(2).toDouble(), mo.at(3).toDouble(), mo.at(4).toDouble(), mo.at(5).toDouble()};
        const Extents e{ex.at(0).toDouble(), ex.at(1).toDouble(), ex.at(2).toDouble(), ex.at(3).toDouble(), ex.at(4).toDouble(), ex.at(5).toDouble()};
        const Mat4 columnView = transposed(fromJson(c.value(QStringLiteral("affine")).toArray()));
        const Mat4 got = navigate(columnView, m, e, Layout::TranslationInColumn);
        const Mat4 want = transposed(fromJson(c.value(QStringLiteral("expected")).toArray()));
        for (size_t i = 0; i < 16; ++i)
            QVERIFY2(std::abs(got[i] - want[i]) < 2e-4 * (1 + std::abs(want[i])), qPrintable(QStringLiteral("element %1: got %2, want %3").arg(i).arg(got[i]).arg(want[i])));
    }

    void rowLayoutIsTheDefaultAndChangesNothing()
    {
        const Mat4 a{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 2, 3, 1};
        const Motion m{5, 6, 7, 8, 9, 10};
        const Extents e{0, 0, 0, 1, 1, 1};
        QCOMPARE(navigate(a, m, e, Layout::TranslationInRow), navigate(a, m, e));
        QCOMPARE(navigate(a, m, e, Layout::Unknown), navigate(a, m, e)); // not knowing means assuming the reference layout
    }

    void transposingTwiceGivesTheOriginal()
    {
        Mat4 a;
        for (size_t i = 0; i < 16; ++i) a[i] = double(i) + 0.5;
        QCOMPARE(transposed(transposed(a)), a);
        QCOMPARE(transposed(a)[1], a[4]);
        QCOMPARE(transposed(a)[11], a[14]);
    }

    void theLayoutIsRecognisedFromWhereTheTranslationIs_data()
    {
        QTest::addColumn<QJsonArray>("m");
        QTest::addColumn<int>("layout");
        QTest::newRow("translation in the last row (reference)") << QJsonArray{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 10, 1} << int(Layout::TranslationInRow);
        QTest::newRow("translation in the last column (DRIFT//LOCK)") << QJsonArray{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 10, 0, 0, 0, 1} << int(Layout::TranslationInColumn);
        QTest::newRow("no translation at all: cannot tell") << QJsonArray{0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1} << int(Layout::Unknown);
        QTest::newRow("translation in both: cannot tell") << QJsonArray{1, 0, 0, 5, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 10, 1} << int(Layout::Unknown);
        QTest::newRow("x only, column") << QJsonArray{1, 0, 0, 2.5, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1} << int(Layout::TranslationInColumn);
        QTest::newRow("y only, row") << QJsonArray{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -3, 0, 1} << int(Layout::TranslationInRow);
        QTest::newRow("tiny rounding noise is not translation") << QJsonArray{1, 0, 0, 1e-12, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 10, 1} << int(Layout::TranslationInRow);
    }
    void theLayoutIsRecognisedFromWhereTheTranslationIs()
    {
        QFETCH(QJsonArray, m);
        QFETCH(int, layout);
        QCOMPARE(int(detectLayout(*matFromJson(m))), layout);
    }

    // ---- speeds that follow the size of the model and the time between updates ----
    void aUnitSizedModelAtSixtyUpdatesASecondIsMovedExactlyAsTheReferenceDoes()
    {
        const Extents unit{-1, -1, -1, 1, 1, 1};
        const Motion raw{40, -30, 20, 120, -80, 10};
        const Motion shaped = shapeMotion(raw, unit, 1.0 / 60.0, Feel{});
        QCOMPARE(shaped.x, raw.x);
        QCOMPARE(shaped.y, raw.y);
        QCOMPARE(shaped.z, raw.z);
        QCOMPARE(shaped.pitch, raw.pitch);
        QCOMPARE(shaped.yaw, raw.yaw);
        QCOMPARE(shaped.roll, raw.roll);
    }

    void translationFollowsTheSizeOfTheModelButRotationDoesNot()
    {
        const Motion raw{100, 100, 100, 100, 100, 100};
        const Motion tiny = shapeMotion(raw, Extents{-0.075, -0.075, -0.075, 0.075, 0.075, 0.075}, 1.0 / 60.0, Feel{});
        const double ratio = 0.15 / 2.0; // this box is 0.15 across, the reference's unit box 2
        QVERIFY(std::abs(tiny.x - 100 * ratio) < 1e-9);
        QVERIFY(std::abs(tiny.y - 100 * ratio) < 1e-9);
        QVERIFY(std::abs(tiny.z - 100 * ratio) < 1e-9);
        QCOMPARE(tiny.pitch, 100.0);
        QCOMPARE(tiny.yaw, 100.0);
        QCOMPARE(tiny.roll, 100.0);
        const Motion big = shapeMotion(raw, Extents{-20, -20, -20, 20, 20, 20}, 1.0 / 60.0, Feel{});
        QVERIFY(std::abs(big.x - 100 * 20.0) < 1e-9);
    }

    void theBoxIsMeasuredByItsDiagonalSoAFlatPartIsNotTreatedAsNothing()
    {
        const Motion raw{100, 0, 0, 0, 0, 0};
        const Motion sheet = shapeMotion(raw, Extents{-5, -5, 0, 5, 5, 0.001}, 1.0 / 60.0, Feel{});
        const double diag = std::sqrt(10.0 * 10.0 + 10.0 * 10.0 + 0.001 * 0.001);
        QVERIFY(std::abs(sheet.x - 100 * diag / (2.0 * std::sqrt(3.0))) < 1e-6);
    }

    void aBoxWithNoSizeFallsBackToTheReferenceScale()
    {
        const Motion raw{100, 100, 100, 100, 100, 100};
        // nothing to measure: use the reference's own scale rather than freezing the view
        for (const Extents &e : {Extents{0, 0, 0, 0, 0, 0}, Extents{1, 1, 1, 1, 1, 1}})
            QVERIFY(std::abs(shapeMotion(raw, e, 1.0 / 60.0, Feel{}).x - 100) < 1e-9);
        // an inverted box is measured by its size all the same
        QVERIFY(std::abs(shapeMotion(raw, Extents{5, 5, 5, -5, -5, -5}, 1.0 / 60.0, Feel{}).x - 100 * 10 / 2.0) < 1e-9);
    }

    void absurdBoxesAreLimited()
    {
        const Motion raw{100, 100, 100, 100, 100, 100};
        const Motion huge = shapeMotion(raw, Extents{-1e300, -1e300, -1e300, 1e300, 1e300, 1e300}, 1.0 / 60.0, Feel{});
        QVERIFY(std::isfinite(huge.x));
        QVERIFY(huge.x <= 100 * 1e4 + 1e-6);
        const Motion speck = shapeMotion(raw, Extents{0, 0, 0, 1e-7, 1e-7, 1e-7}, 1.0 / 60.0, Feel{});
        QVERIFY(speck.x >= 100 * 1e-4 - 1e-9); // never so small the view cannot be moved at all
        const Motion nan = shapeMotion(raw, Extents{std::nan(""), 0, 0, 1, 1, 1}, 1.0 / 60.0, Feel{});
        QVERIFY(std::abs(nan.x - 100) < 1e-9);
    }

    void timeBetweenUpdatesScalesTheStepsAndIsLimited()
    {
        const Extents unit{-1, -1, -1, 1, 1, 1};
        const Motion raw{100, 100, 100, 100, 100, 100};
        QVERIFY(std::abs(shapeMotion(raw, unit, 2.0 / 60.0, Feel{}).x - 200) < 1e-9);   // half the rate, double the step
        QVERIFY(std::abs(shapeMotion(raw, unit, 2.0 / 60.0, Feel{}).pitch - 200) < 1e-9);
        QVERIFY(std::abs(shapeMotion(raw, unit, 0.5 / 60.0, Feel{}).yaw - 50) < 1e-9);
        // a stall (the page froze for a second) must not become one enormous leap
        QVERIFY(std::abs(shapeMotion(raw, unit, 1.0, Feel{}).x - 100 * 6) < 1e-9);
        // and a zero or negative gap (clock hiccup) still moves a little, not backwards or not at all
        QVERIFY(shapeMotion(raw, unit, 0.0, Feel{}).x > 0);
        QVERIFY(shapeMotion(raw, unit, -1.0, Feel{}).x > 0);
    }

    void theFeelMultipliersApplyToTheirOwnMotionOnly()
    {
        const Extents unit{-1, -1, -1, 1, 1, 1};
        const Motion raw{100, 100, 100, 100, 100, 100};
        const Motion m = shapeMotion(raw, unit, 1.0 / 60.0, Feel{2.0, 0.5, 9.0});
        QVERIFY(std::abs(m.x - 200) < 1e-9);
        QVERIFY(std::abs(m.y - 200) < 1e-9);
        QVERIFY(std::abs(m.z - 200) < 1e-9);
        QVERIFY(std::abs(m.pitch - 50) < 1e-9);
        QVERIFY(std::abs(m.roll - 50) < 1e-9);
        // zoom has its own knob and is not touched here
        QCOMPARE(zoomAmount(100, 1.0 / 60.0, Feel{2.0, 0.5, 3.0}), 3 * zoomAmount(100, 1.0 / 60.0, Feel{}));
    }

    // ---- response: subtractive dead zone per axis, then a power curve on each 3-axis group's length (the driver's order)
    void theDefaultResponseChangesNothing()
    {
        const Motion raw{12, -340, 7.5, -3, 350, 1};
        const Motion m = applyResponse(raw, InputResponse{});
        QCOMPARE(m.x, raw.x); QCOMPARE(m.y, raw.y); QCOMPARE(m.z, raw.z);
        QCOMPARE(m.pitch, raw.pitch); QCOMPARE(m.yaw, raw.yaw); QCOMPARE(m.roll, raw.roll);
    }

    void theDeadZoneIsSubtractiveAndKeepsTheSign()
    {
        const Motion m = applyResponse(Motion{10, -10, 50, -50, 11, 0}, InputResponse{10, 1});
        QCOMPARE(m.x, 0.0);      // at the threshold: nothing
        QCOMPARE(m.y, 0.0);      // either side
        QCOMPARE(m.z, 40.0);     // 50 - 10, so it rises from zero with no jump
        QCOMPARE(m.pitch, -40.0);
        QCOMPARE(m.yaw, 1.0);
        QCOMPARE(m.roll, 0.0);
    }

    void theDeadZoneActsOnEachAxisNotOnTheGroup()
    {
        // a small x beside a big z: x is under the threshold and goes, z stays
        const Motion m = applyResponse(Motion{5, 0, 100, 0, 0, 0}, InputResponse{10, 1});
        QCOMPARE(m.x, 0.0);
        QCOMPARE(m.z, 90.0);
    }

    void theCurveActsOnTheLengthOfEachGroupAndKeepsItsDirection()
    {
        // 1.7 on a vector of length 100 (half of M = 200): 200 * 0.5^1.7 = 61.57, so every axis is scaled by 0.6157
        const double k = std::pow(0.5, 0.7);
        const Motion m = applyResponse(Motion{60, 0, 80, 0, 0, 100}, InputResponse{0, 1.7});
        QVERIFY(std::abs(m.x - 60 * k) < 1e-9);
        QVERIFY(std::abs(m.z - 80 * k) < 1e-9);
        QCOMPARE(m.y, 0.0);
        // the rotation group is its own group: 100 alone on roll is half of M as well
        QVERIFY(std::abs(m.roll - 100 * k) < 1e-9);
        // and a push on translation does not bend the rotation group
        const Motion n = applyResponse(Motion{200, 0, 0, 100, 0, 0}, InputResponse{0, 1.7});
        QVERIFY(std::abs(n.x - 200) < 1e-9);          // length M stays M
        QVERIFY(std::abs(n.pitch - 100 * k) < 1e-9);
    }

    void aSecondDeflectionInTheSameGroupCompressesTheFirstToo()
    {
        const double alone = applyResponse(Motion{100, 0, 0, 0, 0, 0}, InputResponse{0, 1.7}).x;
        const double mixed = applyResponse(Motion{100, 0, 100, 0, 0, 0}, InputResponse{0, 1.7}).x;
        QVERIFY(mixed > alone); // longer vector, so a smaller squeeze
    }

    void fullScaleIsFasterThanTheReferenceMaximum()
    {
        // 350 raw is 1.75 M; the curve keeps rising above M (about 2.6 M, per the driver)
        const Motion m = applyResponse(Motion{350, 0, 0, 0, 0, 0}, InputResponse{0, 1.7});
        QVERIFY(std::abs(m.x - 200 * std::pow(1.75, 1.7)) < 1e-6);
        QVERIFY(m.x > 500);
    }

    void theDeadZoneRunsBeforeTheCurve()
    {
        // 30 with a dead zone of 10 leaves 20; the curve then sees 20, not 30
        const double expected = 200 * std::pow(20.0 / 200, 1.7);
        const Motion m = applyResponse(Motion{30, 0, 0, 0, 0, 0}, InputResponse{10, 1.7});
        QVERIFY(std::abs(m.x - expected) < 1e-9);
    }

    void nothingStaysNothingAndOddValuesAreHarmless()
    {
        const Motion zero = applyResponse(Motion{}, InputResponse{20, 2.5});
        QCOMPARE(zero.x, 0.0); QCOMPARE(zero.roll, 0.0);
        // a curve that is not a number or not positive is treated as none; so is a negative or non-finite dead zone
        const Motion raw{100, 0, 0, 0, 0, 0};
        QCOMPARE(applyResponse(raw, InputResponse{-5, std::nan("")}).x, 100.0);
        QCOMPARE(applyResponse(raw, InputResponse{std::nan(""), -1}).x, 100.0);
    }

    void sanitiseKeepsTheResponseInRange()
    {
        const InputResponse r = sanitizeResponse(InputResponse{9999, 99});
        QCOMPARE(r.deadZone, maxDeadZone());
        QCOMPARE(r.curve, maxCurve());
        const InputResponse lo = sanitizeResponse(InputResponse{-1, 0.01});
        QCOMPARE(lo.deadZone, 0.0);
        QCOMPARE(lo.curve, minCurve());
        const InputResponse bad = sanitizeResponse(InputResponse{std::nan(""), std::nan("")});
        QCOMPARE(bad.deadZone, 0.0);
        QCOMPARE(bad.curve, 1.0);
    }

    void zoomIsSlowerThanTheReferenceAndSymmetric()
    {
        const Extents e{-10, -5, 0, 10, 15, 8};
        const double a = zoomAmount(100, 1.0 / 60.0, Feel{});
        QVERIFY(a > 0);
        const Extents in = zoomExtentsBy(e, a), out = zoomExtentsBy(e, -a);
        QVERIFY(in[3] > e[3] && out[3] < e[3]);
        // one step in and one out give back (almost) what we started with
        const Extents back = zoomExtentsBy(in, -a);
        for (size_t i = 0; i < 6; ++i) QVERIFY(std::abs(back[i] - e[i]) < 1e-3 * (1 + std::abs(e[i])));
        // a full-deflection second of pushing must not zoom more than about 3x
        double scale = 1;
        for (int i = 0; i < 60; ++i) scale *= zoomExtentsBy(Extents{1, 1, 1, 1, 1, 1}, zoomAmount(350, 1.0 / 60.0, Feel{}))[0];
        QVERIFY2(scale < 3.5 && scale > 1.5, qPrintable(QString::number(scale)));
        QCOMPARE(zoomAmount(0, 1.0 / 60.0, Feel{}), 0.0);
    }

    void noMotionLeavesAnOrthonormalViewUntouched()
    {
        const Mat4 id = identity();
        const Mat4 out = navigate(id, Motion{}, Extents{-1, -1, -1, 1, 1, 1});
        for (size_t i = 0; i < 16; ++i) QVERIFY(std::abs(out[i] - id[i]) < 1e-12);
    }

    void aRepeatedTwistKeepsTheViewRigid()
    {
        // Thousands of frames must not let the rotation part drift away from orthonormal.
        Mat4 a = identity();
        for (int i = 0; i < 5000; ++i) a = navigate(a, Motion{20, 10, -5, 80, 120, 30}, Extents{-5, -5, -5, 5, 5, 5});
        QVERIFY(std::abs(det3(a) - 1.0) < 1e-6);
        for (int r = 0; r < 3; ++r) {
            double n = 0;
            for (int c = 0; c < 3; ++c) n += a[size_t(r * 4 + c)] * a[size_t(r * 4 + c)];
            QVERIFY(std::abs(n - 1.0) < 1e-6);
        }
    }

    void theBottomRowStaysHomogeneous()
    {
        const Mat4 out = navigate(identity(), Motion{1, 2, 3, 4, 5, 6}, Extents{0, 0, 0, 1, 1, 1});
        QCOMPARE(out[3], 0.0);
        QCOMPARE(out[7], 0.0);
        QCOMPARE(out[11], 0.0);
        QCOMPARE(out[15], 1.0);
    }

    void orthographicZoomScalesExtentsAroundOne()
    {
        const Extents e{-10, -5, 0, 10, 15, 8};
        const Extents z = zoomExtents(e, Motion{0, 100, 0, 0, 0, 0} /* push/pull */);
        const double s = 1.0 + 100 * 0.0002;
        for (size_t i = 0; i < 6; ++i) QVERIFY(std::abs(z[i] - e[i] * s) < 1e-12);
        const Extents none = zoomExtents(e, Motion{50, 0, 50, 5, 5, 5});
        for (size_t i = 0; i < 6; ++i) QCOMPARE(none[i], e[i]); // only the push/pull axis zooms
    }

    void frontViewResetFramesATwentyPercentBiggerBox()
    {
        const Extents e{-10, -5, 0, 10, 15, 8};
        const Extents f = framedExtents(e);
        for (size_t i = 0; i < 6; ++i) QVERIFY(std::abs(f[i] - e[i] * 1.2) < 1e-12);
    }

    // ---- JSON edges: the browser can send anything ----
    void parsesOnlyWellFormedMatricesAndBoxes()
    {
        QVERIFY(matFromJson(QJsonArray{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}));
        QVERIFY(!matFromJson(QJsonArray{1, 2, 3}));                                   // too short
        QVERIFY(!matFromJson(QJsonArray{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, QStringLiteral("x")})); // not a number
        QJsonArray big; for (int i = 0; i < 17; ++i) big.append(1);
        QVERIFY(!matFromJson(big));                                                   // too long
        QVERIFY(!matFromJson(QJsonValue(5).toArray()));
        QVERIFY(extentsFromJson(QJsonArray{0, 0, 0, 1, 1, 1}));
        QVERIFY(!extentsFromJson(QJsonArray{0, 0, 0, 1, 1}));
        QVERIFY(!extentsFromJson(QJsonArray{0, 0, 0, 1, 1, QJsonValue::Null}));
        // NaN/inf can't come through JSON numbers, but a degenerate (all-zero) view must not poison the result
        const Mat4 zero{};
        const Mat4 out = navigate(zero, Motion{1, 1, 1, 1, 1, 1}, Extents{0, 0, 0, 1, 1, 1});
        for (double v : out) QVERIFY(std::isfinite(v));
    }

    void aCollapsedViewRotatesAsIfItFacedStraightAhead()
    {
        // A rotation block of zeros has no orientation; treat it as the neutral one rather than spreading garbage.
        Mat4 collapsed{};
        collapsed[12] = 1; collapsed[13] = 2; collapsed[14] = 3; collapsed[15] = 1;
        Mat4 neutral = identity();
        neutral[12] = 1; neutral[13] = 2; neutral[14] = 3;
        const Motion m{0, 0, 0, 300, 0, 0};
        const Extents e{0, 0, 0, 1, 1, 1};
        const Mat4 a = navigate(collapsed, m, e), b = navigate(neutral, m, e);
        for (size_t i = 12; i < 15; ++i) QVERIFY(std::abs(a[i] - b[i]) < 1e-9);
    }

    void matrixSizeMustBeExactlySixteen()
    {
        QJsonArray seventeen;
        for (int i = 0; i < 17; ++i) seventeen.append(i == 0 || i == 5 || i == 10 || i == 15 ? 1 : 0);
        QVERIFY(!matFromJson(seventeen));
        QJsonArray seven{1, 2, 3, 4, 5, 6, 7};
        QVERIFY(!matFromJson(seven));
        QVERIFY(!extentsFromJson(QJsonArray{0, 0, 0, 1, 1, 1, 1}));
    }

    void roundTripsMatricesThroughJson()
    {
        const Mat4 a = navigate(identity(), Motion{1, 2, 3, 4, 5, 6}, Extents{0, 0, 0, 1, 1, 1});
        const auto back = matFromJson(matToJson(a));
        QVERIFY(back);
        for (size_t i = 0; i < 16; ++i) QCOMPARE((*back)[i], a[i]);
    }
};

QTEST_GUILESS_MAIN(TstViewMath)
#include "tst_viewmath.moc"
