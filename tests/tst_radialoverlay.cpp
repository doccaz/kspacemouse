// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// The radial menu's picture: it shows when the menu opens, follows the lit slice, the puck and the labels, and goes
// away however the menu ends.
#include "daemoncore.h"
#include "fakespnavserver.h"
#include "profileapplier.h"
#include "profileengine.h"
#include "radialmenu.h"
#include "radialoverlay.h"

#include <QFile>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>

using namespace Spnav;

class TstRadialOverlay : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    QTemporaryDir dir;
    DaemonCore *core = nullptr;
    ProfileEngine *engine = nullptr;
    ProfileApplier *applier = nullptr;
    RadialMenu *menu = nullptr;
    RadialOverlay *overlay = nullptr;

    // Repeater delegates are visual children only, so walk the items rather than the QObject tree.
    static bool hasItem(QQuickItem *item, const QString &name)
    {
        if (item->objectName() == name) return true;
        for (QQuickItem *c : item->childItems()) if (hasItem(c, name)) return true;
        return false;
    }
    bool has(const QString &name) const { return hasItem(qobject_cast<QQuickItem *>(overlay->root()), name); }

    void push(double degrees, double fraction)
    {
        const double a = degrees * M_PI / 180.0;
        server.sendRawAxis(0, int(std::lround(350 * fraction * std::sin(a))));
        server.sendRawAxis(2, -int(std::lround(350 * fraction * std::cos(a))));
    }

private Q_SLOTS:
    void init()
    {
        QVERIFY(server.listen());
        server.config = {};
        server.config.nButtons = 2;
        server.useConfigModel();
        server.setStringReply(DevName, "SpaceMouse Test");
        core = new DaemonCore(this);
        core->setSocketPath(server.path());
        core->setReconnectInterval(50);
        engine = new ProfileEngine(this);
        engine->setStorePath(dir.filePath(QStringLiteral("profiles.json")));
        applier = new ProfileApplier(core, engine, this);
        applier->setMarkerPath(dir.filePath(QStringLiteral("muted.json")));
        QFile::remove(dir.filePath(QStringLiteral("muted.json")));
        menu = new RadialMenu(core, applier, this);
        overlay = new RadialOverlay(menu, this);
        core->start();
        QTRY_VERIFY(core->isConnected());
        QTRY_VERIFY(core->hasDevice());
        QTRY_VERIFY(applier->isIdle());
    }
    void cleanup() { delete overlay; delete menu; delete applier; delete engine; delete core; server.stopListening(); }

    void theQmlLoads() { QVERIFY(overlay->root() != nullptr); }

    void hiddenUntilTheMenuOpensAndHiddenAgainWhenItCloses()
    {
        QVERIFY(!overlay->isVisible());
        menu->open();
        QVERIFY(overlay->isVisible());
        menu->close();
        QVERIFY(!overlay->isVisible());
    }

    void cancellingAndPickingHideItToo()
    {
        menu->open();
        QVERIFY(overlay->isVisible());
        menu->cancel();
        QVERIFY(!overlay->isVisible());
        menu->open();
        menu->toggle(); // nothing lit: cancels
        QVERIFY(!overlay->isVisible());
    }

    void itDrawsTheSlicesAndLabelsTheMenuWasGiven()
    {
        menu->setLayout(4, {QStringLiteral("Copy"), QStringLiteral("Paste"), QString(), QStringLiteral("Undo")});
        menu->open();
        QCOMPARE(overlay->root()->property("slotCount").toInt(), 4);
        QCOMPARE(overlay->root()->property("labels").toStringList(), (QStringList{QStringLiteral("Copy"), QStringLiteral("Paste"), QString(), QStringLiteral("Undo")}));
        QVERIFY(has(QStringLiteral("wedge3")));
        QVERIFY(!has(QStringLiteral("wedge4")));
        menu->close();
        menu->setLayout(8, {});
        menu->open();
        QCOMPARE(overlay->root()->property("slotCount").toInt(), 8);
        QVERIFY(has(QStringLiteral("wedge7")));
    }

    void theLitSliceAndThePuckFollowThePuck()
    {
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        push(90, 0.5);
        QTRY_COMPARE(overlay->root()->property("active").toInt(), 2);
        QVERIFY(overlay->root()->property("px").toDouble() > 0.4);
        QVERIFY(qAbs(overlay->root()->property("py").toDouble()) < 0.1);
        push(0, 0.5); // North: the puck dot goes up
        QTRY_VERIFY(overlay->root()->property("py").toDouble() > 0.4);
        QVERIFY(qAbs(overlay->root()->property("px").toDouble()) < 0.1);
        push(0, 0.05);
        QTRY_COMPARE(overlay->root()->property("active").toInt(), -1);
    }

    void aSecondOpenStartsFromTheMiddle()
    {
        menu->open();
        QTRY_COMPARE(server.config.sens, 0.0f);
        push(90, 0.5);
        QTRY_COMPARE(overlay->root()->property("active").toInt(), 2);
        menu->close();
        QTRY_COMPARE(server.config.sens, server.config.sens); // settle
        menu->open();
        QCOMPARE(overlay->root()->property("active").toInt(), -1);
        QCOMPARE(overlay->root()->property("px").toDouble(), 0.0);
    }

    void itIsCentredAndNeverTakesInput()
    {
        menu->open();
        QVERIFY(overlay->window()->flags() & Qt::WindowTransparentForInput);
        QVERIFY(overlay->window()->flags() & Qt::WindowDoesNotAcceptFocus);
        QVERIFY(overlay->window()->flags() & Qt::WindowStaysOnTopHint);
        QCOMPARE(overlay->window()->width(), 360);
    }
};

QTEST_MAIN(TstRadialOverlay)
#include "tst_radialoverlay.moc"
