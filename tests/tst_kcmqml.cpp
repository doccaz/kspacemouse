// SPDX-License-Identifier: GPL-3.0-or-later
// Loads the real KCM QML offscreen against the fake spacenavd and exercises the Buttons tab.
#include "daemoncore.h"
#include "fakespnavserver.h"
#include "settingsmodel.h"

#include <KLocalizedContext>
#include <KLocalizedString>

#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QSignalSpy>
#include <QTest>

using namespace Spnav;

struct FakeKcm : QObject
{
    Q_OBJECT
    Q_PROPERTY(SettingsModel *settings READ settings CONSTANT)
public:
    explicit FakeKcm(SettingsModel *m) : m_model(m) {}
    SettingsModel *settings() { return m_model; }
    SettingsModel *m_model;
};

class TstKcmQml : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    DaemonCore *core = nullptr;
    SettingsModel *model = nullptr;
    FakeKcm *kcm = nullptr;
    QQuickView *view = nullptr;

private Q_SLOTS:
    void initTestCase() { KLocalizedString::setApplicationDomain("kspacemouse"); }
    void init()
    {
        QVERIFY(server.listen());
        server.config = {};
        server.config.nButtons = 3;
        server.config.repeat = -1; // spacenavd default: key repeat off
        server.config.bnAction[1] = 2;
        server.config.kbMap[2] = 0xffbe;
        server.useConfigModel();
        server.setStringReply(DevName, "SpaceMouse Test");
        core = new DaemonCore(this);
        core->setSocketPath(server.path());
        core->setReconnectInterval(50);
        model = new SettingsModel(core, this);
        kcm = new FakeKcm(model);
        core->start();
        QTRY_VERIFY(model->isLoaded());
        QTRY_VERIFY(core->hasDevice());

        view = new QQuickView;
        view->setResizeMode(QQuickView::SizeRootObjectToView);
        view->engine()->rootContext()->setContextObject(new KLocalizedContext(view->engine())); // as the KCM host does
        view->rootContext()->setContextProperty(QStringLiteral("kcm"), kcm);
        view->resize(900, 700);
        view->setSource(QUrl::fromLocalFile(QStringLiteral(KCM_QML_MAIN)));
        QVERIFY2(view->status() == QQuickView::Ready, qPrintable(view->errors().value(0).toString()));
        view->show();
        QVERIFY(QTest::qWaitForWindowExposed(view));
    }
    void cleanup() { delete view; delete kcm; delete model; delete core; server.stopListening(); }

    QQuickItem *rows() { return view->rootObject()->findChild<QQuickItem *>(QStringLiteral("buttonRows")); }

    void failedLoadWhileDaemonIsDownShowsNoErrorBanner()
    {
        server.stopListening();
        QTRY_VERIFY(!model->isAvailable());
        model->revert(); // what the KCM host does at startup via load()
        QTest::qWait(150);
        auto *err = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("errorMessage"));
        QVERIFY(err);
        QVERIFY(!err->property("visible").toBool());
    }

    void selectButtonsTab()
    {
        auto *tabs = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs"));
        QVERIFY(tabs);
        QVERIFY(tabs->setProperty("currentIndex", 2));
        QTest::qWait(100);
    }

    void buttonsTabCreatesOneRowPerButton()
    {
        selectButtonsTab();
        QQuickItem *r = rows();
        QVERIFY(r);
        QTRY_COMPARE(r->property("count").toInt(), 3);
    }

    void editingInTheUiReachesTheModel()
    {
        selectButtonsTab();
        QTRY_COMPARE(rows()->property("count").toInt(), 3);
        // Row 0's combo box: find by walking the delegate item's children
        QQuickItem *row0 = nullptr;
        QMetaObject::invokeMethod(rows(), "itemAt", Q_RETURN_ARG(QQuickItem *, row0), Q_ARG(int, 0));
        QVERIFY(row0);
        const auto combos = row0->findChildren<QQuickItem *>();
        QQuickItem *combo = nullptr;
        for (auto *c : combos)
            if (c->inherits("QQuickComboBox") || QString::fromLatin1(c->metaObject()->className()).contains(QLatin1String("ComboBox")))
                { combo = c; break; }
        QVERIFY(combo);
        QVERIFY(combo->setProperty("currentIndex", 4));
        QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 4));
        QTRY_COMPARE(model->buttonAction().value(0).toInt(), 4);
        QVERIFY(model->isDirty());
    }

    void modelChangesShowUpInTheUi()
    {
        selectButtonsTab();
        QTRY_COMPARE(rows()->property("count").toInt(), 3);
        QQuickItem *row1 = nullptr;
        QMetaObject::invokeMethod(rows(), "itemAt", Q_RETURN_ARG(QQuickItem *, row1), Q_ARG(int, 1));
        QVERIFY(row1);
        QQuickItem *combo = nullptr;
        for (auto *c : row1->findChildren<QQuickItem *>())
            if (QString::fromLatin1(c->metaObject()->className()).contains(QLatin1String("ComboBox"))) { combo = c; break; }
        QVERIFY(combo);
        QCOMPARE(combo->property("currentIndex").toInt(), 2); // from the daemon's bnAction[1]
        model->setButtonActionAt(1, 5);
        QTRY_COMPARE(combo->property("currentIndex").toInt(), 5);
    }

    QQuickItem *byName(const char *name)
    {
        auto *it = view->rootObject()->findChild<QQuickItem *>(QString::fromLatin1(name));
        return it;
    }
    /// Delegate items are not QObject-children of the root, so reach them through their Repeater.
    QQuickItem *axisItem(const char *prefix, int axis)
    {
        QQuickItem *row = nullptr;
        QMetaObject::invokeMethod(byName("axisRows"), "itemAt", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, axis));
        if (!row) return nullptr;
        return row->findChild<QQuickItem *>(QString::fromLatin1(prefix) + QString::number(axis));
    }
    void selectMotionTab()
    {
        auto *tabs = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs"));
        QVERIFY(tabs->setProperty("currentIndex", 1));
        QTest::qWait(100);
    }
    void clickCentre(QQuickItem *item)
    {
        QVERIFY(item);
        QTest::mouseClick(view, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    }

    void everyTabFitsTheDefaultSystemSettingsWidth()
    {
        // System Settings opens a KCM at about 36 grid units (~650 px) and ignores the page's
        // requested width, so no tab may need more than that.
        const char *tabs[] = {"motionPage", "devicePage", "buttonsPage"};
        for (const char *name : tabs) {
            auto *page = byName(name);
            QVERIFY(page);
            QVERIFY2(page->implicitWidth() <= 640, qPrintable(QStringLiteral("%1 needs %2 px").arg(QString::fromLatin1(name)).arg(page->implicitWidth())));
        }
    }

    void motionTabHasOneRowPerAxis()
    {
        selectMotionTab();
        auto *r = byName("axisRows");
        QVERIFY(r);
        QTRY_COMPARE(r->property("count").toInt(), 6);
    }

    void axisRemapComboReachesTheModelAndFollowsIt()
    {
        selectMotionTab();
        auto *combo = axisItem("axisMap", 0);
        QVERIFY(combo);
        QCOMPARE(combo->property("currentIndex").toInt(), 0);
        QCOMPARE(axisItem("axisMap", 3)->property("currentIndex").toInt(), 3);
        model->setAxisMapAt(1, 4); // a change made elsewhere shows up in both combos
        QTRY_COMPARE(axisItem("axisMap", 1)->property("currentIndex").toInt(), 4);
        QTRY_COMPARE(axisItem("axisMap", 4)->property("currentIndex").toInt(), 1);
        QVERIFY(combo->setProperty("currentIndex", 3));
        QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 3));
        QTRY_COMPARE(model->axisMap().value(0).toInt(), 3);
        // the swapped partner's combo follows the model
        QTRY_COMPARE(axisItem("axisMap", 3)->property("currentIndex").toInt(), 0);
    }

    void invertCheckboxReachesTheModel()
    {
        selectMotionTab();
        clickCentre(axisItem("invert", 2));
        QTRY_VERIFY(model->inverted().value(2).toBool());
        QVERIFY(!model->inverted().value(1).toBool());
    }

    void globalDeadzoneLocksTheAxisSpinBoxes()
    {
        selectMotionTab();
        // all axes start at the same dead zone => global mode, per-axis boxes disabled
        QVERIFY(byName("globalDeadzone")->property("checked").toBool());
        QVERIFY(!axisItem("deadzone", 1)->property("enabled").toBool());
        clickCentre(byName("globalDeadzone"));
        QTRY_VERIFY(axisItem("deadzone", 1)->property("enabled").toBool());
        QVERIFY(!byName("globalDeadzoneValue")->property("enabled").toBool());
    }

    void liveBarsMoveOnTheMotionTabToo()
    {
        selectMotionTab();
        server.sendMotion(350, 0, 0, 0, 0, 0);
        QTRY_COMPARE(model->motion().value(0).toDouble(), 1.0);
    }

    void selectDeviceTab()
    {
        auto *tabs = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs"));
        QVERIFY(tabs->setProperty("currentIndex", 3));
        QTest::qWait(100);
    }

    void deviceTabShowsNameAndPath()
    {
        server.setStringReply(DevPath, "/dev/input/event31");
        core->reconnect();
        selectDeviceTab();
        QTRY_COMPARE(byName("devicePathLabel")->property("text").toString(), QStringLiteral("/dev/input/event31"));
        QCOMPARE(byName("deviceNameLabel")->property("text").toString(), QStringLiteral("SpaceMouse Test"));
    }

    void ledAndRepeatControlsReachTheModel()
    {
        selectDeviceTab();
        auto *led = byName("ledCombo");
        QVERIFY(led->setProperty("currentIndex", 0));
        QMetaObject::invokeMethod(led, "activated", Q_ARG(int, 0));
        QTRY_COMPARE(model->led(), 0);
        QVERIFY(!byName("repeatSpin")->property("enabled").toBool()); // daemon default: repeat off
        clickCentre(byName("repeatCheck"));
        QTRY_COMPARE(model->repeatMs(), 250);
        QTRY_VERIFY(byName("repeatSpin")->property("enabled").toBool());
        clickCentre(byName("grabCheck"));
        QTRY_COMPARE(model->grab(), false);
    }

    void saveRestoreAndDefaultsButtonsDriveTheDaemon()
    {
        selectDeviceTab();
        QVERIFY(!byName("saveButton")->property("enabled").toBool()); // nothing to save yet
        model->setSensitivity(2.5);
        QTRY_VERIFY(byName("applyLiveButton")->property("enabled").toBool());
        clickCentre(byName("applyLiveButton"));
        QTRY_COMPARE(server.config.sens, 2.5f);
        QCOMPARE(server.config.saves, 0);       // trying live must not persist
        QTRY_VERIFY(byName("saveButton")->property("enabled").toBool());
        clickCentre(byName("saveButton"));
        QTRY_COMPARE(server.config.saves, 1);
        clickCentre(byName("restoreButton"));
        QTRY_COMPARE(server.config.restores, 1);
        clickCentre(byName("defaultsButton"));
        QTRY_COMPARE(server.config.resets, 1);
    }

    void rendersScreenshotWhenAsked()
    {
        const QString out = qEnvironmentVariable("KSM_SCREENSHOT_DIR");
        if (out.isEmpty()) QSKIP("set KSM_SCREENSHOT_DIR to render PNGs");
        auto *tabs = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs"));
        const char *names[] = {"test", "motion", "buttons", "device"};
        for (int i = 0; i < 4; ++i) {
            tabs->setProperty("currentIndex", i);
            if (i == 0) server.sendMotion(200, -100, 0, 0, 350, 0);
            QTest::qWait(300);
            QVERIFY(view->grabWindow().save(QStringLiteral("%1/kcm_%2.png").arg(out, QString::fromLatin1(names[i]))));
        }
    }
};

QTEST_MAIN(TstKcmQml)
#include "tst_kcmqml.moc"
