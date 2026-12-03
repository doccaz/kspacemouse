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
