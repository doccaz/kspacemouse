// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Loads the real KCM QML offscreen against the fake spacenavd and exercises the Buttons tab.
#include "actionengine.h"
#include "bridgeservice.h"
#include "bridgetesthelpers.h"
#include "fakejoystick.h"
#include "joystickmanager.h"
#include "daemoncore.h"
#include "daemondbus.h"
#include "daemonlink.h"
#include "profileengine.h"
#include "profilesmodel.h"
#include "profilestore.h"
#include "fakespnavserver.h"
#include "settingsmodel.h"

#include <KLocalizedContext>
#include <KLocalizedString>

#include <QClipboard>
#include <QDBusConnection>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QDir>
#include <QTemporaryDir>
#include <QQuickView>
#include <QFile>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuaternion>
#include <QSignalSpy>
#include <QtMath>
#include <QVector3D>
#include <functional>
#include <memory>
#include <QTest>

using namespace Spnav;

#define NEED_BUS() if (!QDBusConnection::sessionBus().isConnected()) QSKIP("no session bus (run via dbus-run-session)")

struct FakeKcm : QObject
{
    Q_OBJECT
    Q_PROPERTY(SettingsModel *settings READ settings CONSTANT)
    Q_PROPERTY(ProfilesModel *profiles READ profiles CONSTANT)
    Q_PROPERTY(DaemonLink *daemon READ daemon CONSTANT)
    Q_PROPERTY(int startTab READ startTab CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
public:
    int startTab() const { return 0; }
    QString version() const { return QStringLiteral(KSM_VERSION); }
    FakeKcm(SettingsModel *m, ProfilesModel *p, DaemonLink *d) : m_model(m), m_profiles(p), m_daemon(d) {}
    SettingsModel *settings() { return m_model; }
    ProfilesModel *profiles() { return m_profiles; }
    DaemonLink *daemon() { return m_daemon; }
    SettingsModel *m_model;
    ProfilesModel *m_profiles;
    DaemonLink *m_daemon;
};

struct BridgeRig {
    QTemporaryDir dir;
    std::unique_ptr<DaemonDBus> dbus;
    std::unique_ptr<BridgeService> bridge;
    QString svc;
    ~BridgeRig() { QDBusConnection::sessionBus().unregisterService(svc); }
};

struct JoystickRig {
    QTemporaryDir dir;
    FakeJoystick joy;
    ProfileEngine engine;
    std::unique_ptr<DaemonDBus> dbus;
    std::unique_ptr<JoystickManager> manager;
    QString svc;
    ~JoystickRig() { QDBusConnection::sessionBus().unregisterService(svc); }
};

struct QuietSender : InputSender {
    bool available() override { return true; }
    QString error() const override { return QString(); }
    void press(int) override {}
    void release(int) override {}
};

struct ActionRig {
    QTemporaryDir dir;
    QuietSender sender;
    std::unique_ptr<DaemonDBus> dbus;
    std::unique_ptr<ActionEngine> engine;
    QString svc;
    ~ActionRig() { QDBusConnection::sessionBus().unregisterService(svc); }
};

class TstKcmQml : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    DaemonCore *core = nullptr;
    SettingsModel *model = nullptr;
    ProfilesModel *profilesModel = nullptr;
    DaemonLink *daemonLink = nullptr;
    QTemporaryDir profDir;
    FakeKcm *kcm = nullptr;
    QQuickView *view = nullptr;

private Q_SLOTS:
    void initTestCase() { KLocalizedString::setApplicationDomain("kspacemouse"); }
    /// A shown view of the real main.qml over the fixtures, as the KCM host would create it.
    QQuickView *makeView()
    {
        auto *v = new QQuickView;
        v->setResizeMode(QQuickView::SizeRootObjectToView);
        v->engine()->rootContext()->setContextObject(new KLocalizedContext(v->engine())); // as the KCM host does
        v->rootContext()->setContextProperty(QStringLiteral("kcm"), kcm);
        v->resize(900, 700);
        v->setSource(QUrl::fromLocalFile(QStringLiteral(KCM_QML_MAIN)));
        if (v->status() != QQuickView::Ready) {
            qWarning() << v->errors();
            delete v;
            return nullptr;
        }
        v->show();
        if (!QTest::qWaitForWindowExposed(v)) { delete v; return nullptr; }
        return v;
    }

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
        {
            Profile a, b;
            a.id = QStringLiteral("blender"); a.name = QStringLiteral("Blender"); a.appIds = {QStringLiteral("org.blender.Blender")};
            a.motion.sensitivity = 2.0;
            b.id = QStringLiteral("freecad"); b.name = QStringLiteral("FreeCAD"); b.classes = {QStringLiteral("FreeCAD")};
            b.buttons.setAction(1, *Action::fromKeyText(QStringLiteral("ctrl+z"), true));
            a.buttons.setNothing(0);
            QString err;
            QVERIFY(ProfileStore::save(profDir.filePath(QStringLiteral("p.json")), ProfileSet{{a, b}, {}}, &err));
        }
        profilesModel = new ProfilesModel(this);
        profilesModel->setStorePath(profDir.filePath(QStringLiteral("p.json")));
        QVERIFY(profilesModel->load());
        daemonLink = new DaemonLink(this); // never started: there is no daemon in these tests
        kcm = new FakeKcm(model, profilesModel, daemonLink);
        core->start();
        QTRY_VERIFY(model->isLoaded());
        QTRY_VERIFY(core->hasDevice());

        view = makeView();
        QVERIFY(view);
    }
    void cleanup() { delete view; delete kcm; delete daemonLink; delete profilesModel; delete model; delete core; server.stopListening(); }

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

    void staleErrorIsClearedOnceTheSettingsHaveLoaded()
    {
        // At startup the host's first load() can fail a moment before the connection comes up, and
        // the failure is announced after it did. The banner must not outlive a successful load.
        auto *err = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("errorMessage"));
        QVERIFY(err);
        QMetaObject::invokeMethod(model, "finished", Q_ARG(bool, false), Q_ARG(QString, QStringLiteral("spacenavd is not running")));
        QTRY_VERIFY(err->property("visible").toBool()); // the race: error while available
        QMetaObject::invokeMethod(model, "loadedChanged");
        QTRY_VERIFY(!err->property("visible").toBool());
    }

    void selectButtonsTab()
    {
        auto *tabs = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs"));
        QVERIFY(tabs);
        QVERIFY(tabs->setProperty("currentIndex", 4));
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
        QVERIFY(tabs->setProperty("currentIndex", 3));
        QTest::qWait(100);
    }
    void clickCentre(QQuickItem *item)
    {
        QVERIFY(item);
        QTest::mouseClick(view, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    }

    void everyTabFitsTheDefaultSystemSettingsWidth()
    {
        // System Settings opens a KCM about 36 grid units wide and ignores the width a page asks for, so
        // no tab may need more. Widths depend on the font, so measure with a pinned, fairly wide one.
        if (!QFontDatabase::hasFamily(QStringLiteral("DejaVu Sans"))) QSKIP("DejaVu Sans is not installed");
        const QFont saved = QGuiApplication::font();
        QGuiApplication::setFont(QFont(QStringLiteral("DejaVu Sans"), 9));
        std::unique_ptr<QQuickView> v(makeView()); // built after the font change, so it lays out with it
        QGuiApplication::setFont(saved);
        QVERIFY(v);
        QQmlComponent guComp(v->engine());
        guComp.setData("import QtQuick\nimport org.kde.kirigami as K\nQtObject { property int gu: K.Units.gridUnit }", QUrl());
        std::unique_ptr<QObject> guObj(guComp.create());
        QVERIFY(guObj);
        const int limit = guObj->property("gu").toInt() * 34; // the window is 36 grid units; leave room for scrollbar and margins
        const char *tabs[] = {"overviewPage", "motionPage", "devicePage", "buttonsPage", "profilesPage", "bridgePage", "actionsPage", "gamepadPage"};
        for (const char *name : tabs) {
            auto *page = v->rootObject()->findChild<QQuickItem *>(QString::fromLatin1(name));
            QVERIFY2(page, name);
            qInfo() << "page width" << name << page->implicitWidth() << "limit" << limit;
            QVERIFY2(page->implicitWidth() <= limit, qPrintable(QStringLiteral("%1 needs %2 px, the limit is %3").arg(QString::fromLatin1(name)).arg(page->implicitWidth()).arg(limit)));
        }
    }

    // ---- Profiles tab: what the buttons do while a profile applies ----
    QQuickItem *profileButtonPart(int button, const char *name)
    {
        QQuickItem *row = nullptr;
        QMetaObject::invokeMethod(byName("profileButtonRows"), "itemAt", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, button));
        return row ? row->findChild<QQuickItem *>(QString::fromLatin1(name)) : nullptr;
    }
    void pickProfileButtonMode(int button, int index)
    {
        auto *combo = profileButtonPart(button, "profileButtonMode");
        QVERIFY(combo);
        QVERIFY(combo->setProperty("currentIndex", index));
        QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, index));
    }

    void profilesTabHasOneButtonRowPerDeviceButtonAndStartsOnTheGlobalAction()
    {
        selectProfilesTab();
        profilesModel->setCurrent(0); // Blender in the fixture has "nothing" for button 0 only
        QTRY_COMPARE(byName("profileButtonRows")->property("count").toInt(), 3);
        QCOMPARE(profileButtonPart(1, "profileButtonMode")->property("currentIndex").toInt(), 0); // same as everywhere
        QCOMPARE(profileButtonPart(2, "profileButtonMode")->property("currentIndex").toInt(), 0);
        QVERIFY(!profileButtonPart(1, "profileButtonKeys")->property("visible").toBool());
    }

    void profilesTabShowsTheButtonsAProfileAlreadyOverrides()
    {
        selectProfilesTab();
        profilesModel->setCurrent(0);
        QTRY_COMPARE(profileButtonPart(0, "profileButtonMode")->property("currentIndex").toInt(), 1); // nothing
        profilesModel->setCurrent(1); // FreeCAD: button 1 holds ctrl+z
        QTRY_COMPARE(profileButtonPart(1, "profileButtonMode")->property("currentIndex").toInt(), 2); // press keys
        QCOMPARE(profileButtonPart(1, "profileButtonKeys")->property("text").toString(), QStringLiteral("ctrl+z"));
        QVERIFY(profileButtonPart(1, "profileButtonHold")->property("checked").toBool());
        QCOMPARE(profileButtonPart(0, "profileButtonMode")->property("currentIndex").toInt(), 0); // FreeCAD says nothing about 0
    }

    void profilesTabChoosingNothingAndSameAsEverywhereEditsTheProfile()
    {
        selectProfilesTab();
        profilesModel->setCurrent(1);
        QVERIFY(!profilesModel->isDirty());
        pickProfileButtonMode(2, 1); // nothing
        QTRY_VERIFY(profilesModel->buttons().contains(QStringLiteral("2")));
        QVERIFY(profilesModel->isDirty()); // saved with Apply, like the rest of the profile
        pickProfileButtonMode(2, 0); // same as everywhere
        QTRY_VERIFY(!profilesModel->buttons().contains(QStringLiteral("2")));
    }

    void profilesTabTypingKeysAndClicksEditTheProfile()
    {
        selectProfilesTab();
        profilesModel->setCurrent(1);
        pickProfileButtonMode(2, 2); // press keys: nothing typed yet, nothing set
        QTRY_VERIFY(profileButtonPart(2, "profileButtonKeys")->property("visible").toBool());
        QVERIFY(!profilesModel->buttons().contains(QStringLiteral("2")));
        auto *keys = profileButtonPart(2, "profileButtonKeys");
        keys->setProperty("text", QStringLiteral("shift+space"));
        QMetaObject::invokeMethod(keys, "editingFinished");
        QTRY_VERIFY(profilesModel->buttons().contains(QStringLiteral("2")));
        QCOMPARE(profilesModel->buttons().value(QStringLiteral("2")).toMap().value(QStringLiteral("keys")).toString(), QStringLiteral("shift+space"));
        auto *hold = profileButtonPart(2, "profileButtonHold");
        QVERIFY(hold->setProperty("checked", true));
        QMetaObject::invokeMethod(hold, "toggled");
        QTRY_VERIFY(profilesModel->buttons().value(QStringLiteral("2")).toMap().value(QStringLiteral("hold")).toBool());
        // a click instead
        pickProfileButtonMode(2, 3);
        QTRY_COMPARE(profilesModel->buttons().value(QStringLiteral("2")).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("click"));
        QCOMPARE(profilesModel->buttons().value(QStringLiteral("2")).toMap().value(QStringLiteral("mouse")).toString(), QStringLiteral("left"));
        auto *mouse = profileButtonPart(2, "profileButtonClick");
        QVERIFY(mouse->setProperty("currentIndex", 1));
        QMetaObject::invokeMethod(mouse, "activated", Q_ARG(int, 1));
        QTRY_COMPARE(profilesModel->buttons().value(QStringLiteral("2")).toMap().value(QStringLiteral("mouse")).toString(), QStringLiteral("middle"));
    }

    void profilesTabTemplateMenuAddsAProfileForAKnownApplication()
    {
        selectProfilesTab();
        const int before = profilesModel->rowCount();
        auto *button = byName("templateProfileButton");
        QVERIFY(button);
        QVERIFY(button->property("enabled").toBool());
        QVERIFY(button->property("visible").toBool());
        // menu entries are not items of the page, so look through the QObject tree
        auto *root = view->rootObject();
        auto *menu = root->findChild<QObject *>(QStringLiteral("templateMenu"));
        QVERIFY(menu);
        QCOMPARE(menu->property("count").toInt(), profilesModel->templateNames().size()); // one entry per template
        QQuickItem *item = nullptr;
        QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, 0));
        QVERIFY(item);
        QCOMPARE(item->property("text").toString(), profilesModel->templateNames().first());
        QQuickItem *last = nullptr;
        QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, last), Q_ARG(int, profilesModel->templateNames().size() - 1));
        QCOMPARE(last->property("text").toString(), profilesModel->templateNames().last());
        QMetaObject::invokeMethod(last, "triggered"); // the last entry, so a wrong index shows
        QTRY_COMPARE(profilesModel->rowCount(), before + 1);
        QCOMPARE(profilesModel->currentName(), profilesModel->templateNames().last());
        QVERIFY(profilesModel->overrideAxisSensitivity());
    }

    void profilesTabScrollRunAndMacroEditTheProfile()
    {
        selectProfilesTab();
        profilesModel->setCurrent(1);
        pickProfileButtonMode(2, 4); // scroll
        QTRY_VERIFY(profilesModel->buttons().contains(QStringLiteral("2")));
        QCOMPARE(profilesModel->buttons().value(QStringLiteral("2")).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("scroll"));
        auto *dir = profileButtonPart(2, "profileButtonScrollDirection");
        QVERIFY(dir->setProperty("currentIndex", 2));
        QMetaObject::invokeMethod(dir, "activated", Q_ARG(int, 2));
        QTRY_COMPARE(profilesModel->buttons().value(QStringLiteral("2")).toMap().value(QStringLiteral("direction")).toString(), QStringLiteral("left"));
        auto *notches = profileButtonPart(2, "profileButtonScrollNotches");
        QVERIFY(notches->setProperty("value", 3));
        QMetaObject::invokeMethod(notches, "valueModified");
        QTRY_COMPARE(profilesModel->buttons().value(QStringLiteral("2")).toMap().value(QStringLiteral("notches")).toInt(), 3);
        // run a command
        pickProfileButtonMode(2, 5);
        QTRY_VERIFY(profileButtonPart(2, "profileButtonRun")->property("visible").toBool());
        auto *run = profileButtonPart(2, "profileButtonRun");
        run->setProperty("text", QStringLiteral("firefox --new-window"));
        QMetaObject::invokeMethod(run, "editingFinished");
        QTRY_COMPARE(profilesModel->buttons().value(QStringLiteral("2")).toMap().value(QStringLiteral("command")).toString(), QStringLiteral("firefox --new-window"));
        // and a macro, with a bad one refused first
        pickProfileButtonMode(2, 6);
        auto *macro = profileButtonPart(2, "profileButtonMacro");
        macro->setProperty("text", QStringLiteral("ctrl+banana"));
        QMetaObject::invokeMethod(macro, "editingFinished");
        QTRY_VERIFY(profileButtonPart(2, "profileButtonProblem")->property("text").toString().contains(QStringLiteral("banana")));
        macro->setProperty("text", QStringLiteral("ctrl+a; wait 50; ctrl+c"));
        QMetaObject::invokeMethod(macro, "editingFinished");
        QTRY_COMPARE(profilesModel->buttons().value(QStringLiteral("2")).toMap().value(QStringLiteral("macro")).toString(), QStringLiteral("ctrl+a; wait 50; ctrl+c"));
        // it shows back when the profile is selected again
        profilesModel->setCurrent(0);
        profilesModel->setCurrent(1);
        QTRY_COMPARE(profileButtonPart(2, "profileButtonMode")->property("currentIndex").toInt(), 6);
        QCOMPARE(profileButtonPart(2, "profileButtonMacro")->property("text").toString(), QStringLiteral("ctrl+a; wait 50; ctrl+c"));
        // and a macro and a command the page never typed itself show up in a profile's rows
        profilesModel->setCurrent(0);
        QCOMPARE(profilesModel->setButtonMacro(1, QStringLiteral("f5; wait 20; f6")), QString());
        QCOMPARE(profilesModel->setButtonRun(2, QStringLiteral("ls -l")), QString());
        profilesModel->setCurrent(1);
        profilesModel->setCurrent(0);
        QTRY_COMPARE(profileButtonPart(1, "profileButtonMode")->property("currentIndex").toInt(), 6);
        QCOMPARE(profileButtonPart(1, "profileButtonMacro")->property("text").toString(), QStringLiteral("f5; wait 20; f6"));
        QCOMPARE(profileButtonPart(2, "profileButtonRun")->property("text").toString(), QStringLiteral("ls -l"));
    }

    // the radial menu editor of a button row, and one of its slice rows' parts
    QObject *radialEditorOf(QQuickItem *row) { return row ? row->findChild<QObject *>(QStringLiteral("radialEditor")) : nullptr; }
    QQuickItem *radialPart(QObject *editor, int slice, const char *name)
    {
        auto *rows = editor ? editor->findChild<QObject *>(QStringLiteral("radialRows")) : nullptr;
        QQuickItem *row = nullptr;
        if (rows) QMetaObject::invokeMethod(rows, "itemAt", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, slice));
        return row ? row->findChild<QQuickItem *>(QString::fromLatin1(name)) : nullptr;
    }
    void setRadialSlice(QObject *editor, int slice, int mode, const QString &text, const QString &label = QString())
    {
        auto *m = radialPart(editor, slice, "radialMode");
        QVERIFY(m);
        QVERIFY(m->setProperty("currentIndex", mode));
        QMetaObject::invokeMethod(m, "activated", Q_ARG(int, mode));
        if (mode == 1) radialPart(editor, slice, "radialKeys")->setProperty("text", text);
        if (mode == 4) radialPart(editor, slice, "radialRun")->setProperty("text", text);
        if (mode == 5) radialPart(editor, slice, "radialMacro")->setProperty("text", text);
        radialPart(editor, slice, "radialLabel")->setProperty("text", label);
    }

    void profilesTabRadialMenuIsEditedInADialogAndSavedIntoTheProfile()
    {
        selectProfilesTab();
        profilesModel->setCurrent(1);
        auto *row = profileButtonPart(2, "profileButtonMode")->parentItem();
        while (row && !radialEditorOf(row)) row = row->parentItem();
        QVERIFY(row);
        auto *editor = radialEditorOf(row);
        QVERIFY(editor);
        pickProfileButtonMode(2, 7); // radial menu: the dialog opens, nothing is saved yet
        QTRY_VERIFY(editor->property("visible").toBool());
        QVERIFY(!profilesModel->buttons().contains(QStringLiteral("2")));
        // a mistake in a slice is explained and nothing is saved
        setRadialSlice(editor, 0, 1, QStringLiteral("ctrl+insert"), QStringLiteral("Copy"));
        setRadialSlice(editor, 1, 1, QStringLiteral("ctrl+banana"));
        QMetaObject::invokeMethod(editor, "trySave");
        QTRY_VERIFY(editor->property("problem").toString().contains(QStringLiteral("Slice 2")));
        QVERIFY(editor->property("visible").toBool());
        QVERIFY(!profilesModel->buttons().contains(QStringLiteral("2")));
        // fixed, it saves, closes, and the row shows it
        setRadialSlice(editor, 1, 1, QStringLiteral("shift+insert"), QStringLiteral("Paste"));
        QMetaObject::invokeMethod(editor, "trySave");
        QTRY_VERIFY(!editor->property("visible").toBool());
        QTRY_COMPARE(profilesModel->buttons().value(QStringLiteral("2")).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("radial"));
        const QVariantMap radial = profilesModel->buttons().value(QStringLiteral("2")).toMap().value(QStringLiteral("radial")).toMap();
        QCOMPARE(radial.value(QStringLiteral("slotCount")).toInt(), 4);
        QCOMPARE(radial.value(QStringLiteral("slots")).toList().at(1).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("shift+insert"));
        QVERIFY(profilesModel->isDirty());
        QCOMPARE(profileButtonPart(2, "profileButtonMode")->property("currentIndex").toInt(), 7);
        QTRY_VERIFY(profileButtonPart(2, "profileButtonRadialSummary")->property("text").toString().contains(QStringLiteral("2 of 4")));
        // opened again it shows what was saved, and eight slices can be chosen
        QMetaObject::invokeMethod(profileButtonPart(2, "profileButtonRadialEdit"), "clicked");
        QTRY_VERIFY(editor->property("visible").toBool());
        QCOMPARE(radialPart(editor, 0, "radialKeys")->property("text").toString(), QStringLiteral("ctrl+insert"));
        QCOMPARE(radialPart(editor, 1, "radialLabel")->property("text").toString(), QStringLiteral("Paste"));
        auto *count = editor->findChild<QObject *>(QStringLiteral("radialSliceCount"));
        QVERIFY(count->setProperty("currentIndex", 1));
        QMetaObject::invokeMethod(count, "activated", Q_ARG(int, 1));
        QTRY_VERIFY(radialPart(editor, 7, "radialMode"));
        QCOMPARE(radialPart(editor, 0, "radialKeys")->property("text").toString(), QStringLiteral("ctrl+insert")); // kept
        auto *flick = editor->findChild<QObject *>(QStringLiteral("radialFlick"));
        QVERIFY(flick->setProperty("checked", true));
        QMetaObject::invokeMethod(flick, "toggled");
        QMetaObject::invokeMethod(editor, "trySave");
        QTRY_VERIFY(!editor->property("visible").toBool());
        const QVariantMap eight = profilesModel->buttons().value(QStringLiteral("2")).toMap().value(QStringLiteral("radial")).toMap();
        QCOMPARE(eight.value(QStringLiteral("slotCount")).toInt(), 8);
        QVERIFY(eight.value(QStringLiteral("flick")).toBool());
    }

    void cancellingTheRadialEditorPutsTheRowBack()
    {
        selectProfilesTab();
        profilesModel->setCurrent(1);
        auto *row = profileButtonPart(1, "profileButtonMode")->parentItem();
        while (row && !radialEditorOf(row)) row = row->parentItem();
        QVERIFY(row);
        auto *editor = radialEditorOf(row);
        const int before = profileButtonPart(1, "profileButtonMode")->property("currentIndex").toInt();
        const QVariantMap had = profilesModel->buttons().value(QStringLiteral("1")).toMap();
        pickProfileButtonMode(1, 7);
        QTRY_VERIFY(editor->property("visible").toBool());
        QCOMPARE(profileButtonPart(1, "profileButtonMode")->property("currentIndex").toInt(), 7);
        QMetaObject::invokeMethod(editor, "close");
        QTRY_VERIFY(!editor->property("visible").toBool());
        QTRY_COMPARE(profileButtonPart(1, "profileButtonMode")->property("currentIndex").toInt(), before);
        QCOMPARE(profilesModel->buttons().value(QStringLiteral("1")).toMap(), had); // nothing changed
    }

    void profilesTabRefusesABadComboAndSaysWhy()
    {
        selectProfilesTab();
        profilesModel->setCurrent(1);
        pickProfileButtonMode(2, 2);
        auto *keys = profileButtonPart(2, "profileButtonKeys");
        keys->setProperty("text", QStringLiteral("ctrl+banana"));
        QMetaObject::invokeMethod(keys, "editingFinished");
        QTest::qWait(100);
        QVERIFY(!profilesModel->buttons().contains(QStringLiteral("2")));
        QVERIFY(profileButtonPart(2, "profileButtonProblem")->property("visible").toBool());
        QVERIFY(profileButtonPart(2, "profileButtonProblem")->property("text").toString().contains(QStringLiteral("banana")));
        keys->setProperty("text", QStringLiteral("ctrl+x"));
        QMetaObject::invokeMethod(keys, "editingFinished");
        QTRY_VERIFY(profilesModel->buttons().contains(QStringLiteral("2")));
        QTRY_VERIFY(!profileButtonPart(2, "profileButtonProblem")->property("visible").toBool());
    }

    void profilesTabAHalfFinishedRowDoesNotFollowYouToAnotherProfile()
    {
        selectProfilesTab();
        profilesModel->setCurrent(1);
        pickProfileButtonMode(2, 2); // "Press keys", nothing typed yet
        QTRY_VERIFY(profileButtonPart(2, "profileButtonKeys")->property("visible").toBool());
        profilesModel->setCurrent(0);
        QTRY_COMPARE(profileButtonPart(2, "profileButtonMode")->property("currentIndex").toInt(), 0);
        QVERIFY(!profileButtonPart(2, "profileButtonKeys")->property("visible").toBool());
    }

    void profilesTabChangingProfileShowsTheOthersButtons()
    {
        selectProfilesTab();
        profilesModel->setCurrent(1);
        pickProfileButtonMode(2, 1);
        QTRY_VERIFY(profilesModel->buttons().contains(QStringLiteral("2")));
        profilesModel->setCurrent(0);
        QTRY_COMPARE(profileButtonPart(2, "profileButtonMode")->property("currentIndex").toInt(), 0); // Blender has no say about button 2
    }

    // ---- Actions tab ----
    std::unique_ptr<ActionRig> startActionDaemon(bool withEngine = true)
    {
        auto r = std::make_unique<ActionRig>();
        r->svc = QStringLiteral("org.kde.kspacemouse.actionstab%1").arg(QCoreApplication::applicationPid());
        r->dbus = std::make_unique<DaemonDBus>(core);
        if (withEngine) {
            r->engine = std::make_unique<ActionEngine>(core, &r->sender);
            r->engine->setSettingsPath(r->dir.filePath(QStringLiteral("actions.json")));
            r->dbus->setActionEngine(r->engine.get());
        }
        if (!r->dbus->registerOn(QDBusConnection::sessionBus(), r->svc)) return nullptr;
        daemonLink->setService(r->svc);
        daemonLink->start();
        return r;
    }
    void selectActionsTab()
    {
        auto *tabs = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs"));
        QVERIFY(tabs->setProperty("currentIndex", 8));
        QTest::qWait(100);
    }
    QQuickItem *actionPart(int button, const char *name)
    {
        QQuickItem *row = nullptr;
        QMetaObject::invokeMethod(byName("actionRows"), "itemAt", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, button));
        return row ? row->findChild<QQuickItem *>(QString::fromLatin1(name)) : nullptr;
    }

    // ---- Overview tab ----
    QQuickItem *tabBar() { return view->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs")); }

    void overviewIsTheFirstTabAndTheOneTheModuleOpensOn()
    {
        QCOMPARE(tabBar()->property("currentIndex").toInt(), 0);
        QVERIFY(byName("overviewPage"));
        QVERIFY(byName("overviewPage")->isVisible());
        QVERIFY(!byName("motionPage")->isVisible());
    }

    void overviewNamesTheDeviceOrSaysThereIsNone()
    {
        QTRY_VERIFY(core->hasDevice());
        QVERIFY2(byName("overviewDevice")->property("text").toString().contains(core->deviceName()), qPrintable(byName("overviewDevice")->property("text").toString()));
        server.config.nButtons = 2;
        server.dropClient(); // the device goes away
        QTRY_VERIFY(!core->hasDevice());
        QTRY_VERIFY(byName("overviewDevice")->property("text").toString().contains(QStringLiteral("No device"), Qt::CaseInsensitive));
    }

    void overviewSaysHowToStartTheDaemonWhenItIsNotRunning()
    {
        QVERIFY(!daemonLink->isRunning());
        QVERIFY(byName("overviewDaemon")->property("text").toString().contains(QStringLiteral("not running"), Qt::CaseInsensitive));
        QVERIFY(byName("overviewDaemonHint")->property("visible").toBool());
        QVERIFY(byName("overviewStartDaemon")->property("visible").toBool()); // Quit leaves it stopped
        QVERIFY(byName("overviewDaemonHint")->property("text").toString().contains(QStringLiteral("systemctl --user")));
        QVERIFY(byName("overviewActions")->property("text").toString().contains(QStringLiteral("daemon"), Qt::CaseInsensitive)); // actions need it
    }

    void overviewCopyButtonPutsTheStartCommandOnTheClipboard()
    {
        auto *button = byName("overviewCopyDaemonCommand");
        QVERIFY(button);
        QVERIFY(button->property("visible").toBool());
        QGuiApplication::clipboard()->setText(QStringLiteral("untouched"));
        QMetaObject::invokeMethod(button, "clicked");
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("systemctl --user enable --now kspacemouse-daemon.service"));
        QVERIFY(button->property("copied").toBool());
    }

    void overviewReportsARunningDaemonItsProfileAndButtonActions()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->actionsAvailable());
        QTRY_VERIFY(byName("overviewDaemon")->property("text").toString().contains(QStringLiteral("running")));
        QVERIFY(!byName("overviewDaemon")->property("text").toString().contains(QStringLiteral("not running")));
        QVERIFY(!byName("overviewDaemonHint")->property("visible").toBool());
        QVERIFY(byName("overviewActions")->property("text").toString().contains(QStringLiteral("ready"), Qt::CaseInsensitive));
        QVERIFY(byName("overviewProfile")->property("text").toString().contains(QStringLiteral("No profile"), Qt::CaseInsensitive));
    }

    void overviewSaysWhenARunningDaemonCannotRunButtonActions()
    {
        NEED_BUS();
        auto rig = startActionDaemon(false); // a daemon with no action engine
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->isRunning());
        QTRY_VERIFY(byName("overviewActions")->property("text").toString().contains(QStringLiteral("not available")));
        QVERIFY(!byName("overviewActions")->property("text").toString().endsWith(QLatin1Char(':'))); // never a blank reason
    }

    void overviewNamesTheActiveProfile()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        Profile p;
        p.id = QStringLiteral("blender");
        p.name = QStringLiteral("Blender work");
        p.appIds = {QStringLiteral("org.blender.Blender")};
        QString err;
        QVERIFY(ProfileStore::save(profDir.filePath(QStringLiteral("p.json")), ProfileSet{{p}, {}}, &err));
        ProfileEngine engine;
        engine.setStorePath(profDir.filePath(QStringLiteral("p.json")));
        QVERIFY(engine.reload());
        rig->dbus->setProfileEngine(&engine);
        daemonLink->start(); // read the daemon again now that it has an engine
        QTRY_VERIFY(daemonLink->isRunning());
        engine.setActiveWindow({QStringLiteral("org.blender.Blender"), QStringLiteral("blender"), QStringLiteral("Cube")});
        QTRY_COMPARE(daemonLink->activeProfile(), QStringLiteral("blender"));
        QTRY_VERIFY2(byName("overviewProfile")->property("text").toString().contains(QStringLiteral("blender")), qPrintable(byName("overviewProfile")->property("text").toString()));
        rig->dbus->setProfileEngine(nullptr);
    }

    void overviewSaysWhatTheBridgeIsDoing()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->isRunning());
        // a daemon with no bridge service at all
        QTRY_VERIFY(byName("overviewBridge")->property("text").toString().contains(QStringLiteral("needs the daemon")));
        // a bridge that is switched off
        QTemporaryDir bridgeDir;
        BridgeService bridge(core);
        bridge.setSettingsPath(bridgeDir.filePath(QStringLiteral("bridge.json")));
        bridge.setCertificateDir(bridgeDir.filePath(QStringLiteral("certs")));
        rig->dbus->setBridgeService(&bridge);
        bridge.load();
        QTRY_VERIFY2(byName("overviewBridge")->property("text").toString().contains(QStringLiteral("off")), qPrintable(byName("overviewBridge")->property("text").toString()));
        QVERIFY(byName("overviewBridge")->property("text").toString().contains(QStringLiteral("Bridge tab")));
        rig->dbus->setBridgeService(nullptr);
    }

    void overviewShortcutsOpenTheirTabs()
    {
        const struct { const char *button; int tab; } go[] = {{"overviewGoTest", 1}, {"overviewGoMotion", 3}, {"overviewGoButtons", 4},
                                                              {"overviewGoProfiles", 5}, {"overviewGoActions", 8}, {"overviewGoBridge", 7}};
        for (const auto &g : go) {
            tabBar()->setProperty("currentIndex", 0);
            QVERIFY2(byName(g.button), g.button);
            QMetaObject::invokeMethod(byName(g.button), "clicked");
            QCOMPARE(tabBar()->property("currentIndex").toInt(), g.tab);
        }
    }

    void overviewShowsTheVersion()
    {
        const QString t = byName("overviewVersion")->property("text").toString();
        QVERIFY(t.contains(QStringLiteral(KSM_VERSION)));
        QVERIFY(t.contains(QStringLiteral("github.com/doccaz/kspacemouse"))); // where to find the project
        QVERIFY(t.contains(QStringLiteral("GPL")));                             // and under what licence
        QVERIFY(!t.contains(QStringLiteral("menu")));                           // no pointing at menus that do not exist
    }

    void actionsTabSaysSoWhenTheDaemonIsNotRunning()
    {
        selectActionsTab();
        QVERIFY(byName("actionsPage"));
        QTRY_VERIFY(byName("actionsDaemonMissing")->property("visible").toBool());
        QVERIFY(!actionPart(0, "actionTypeCombo")->property("enabled").toBool());
    }

    void actionsTabSaysSoWhenTheDaemonCannotDoActions()
    {
        NEED_BUS();
        auto rig = startActionDaemon(false);
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->isRunning());
        selectActionsTab();
        QTRY_VERIFY(byName("actionsUnavailable")->property("visible").toBool());
        QVERIFY(!actionPart(0, "actionTypeCombo")->property("enabled").toBool());
    }

    void actionsTabHasOneRowPerDeviceButtonAndStartsOnNothing()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->actionsAvailable());
        selectActionsTab();
        QTRY_COMPARE(byName("actionRows")->property("count").toInt(), 3); // the test device has three buttons
        for (int i = 0; i < 3; ++i) {
            QVERIFY(actionPart(i, "actionTypeCombo")->property("enabled").toBool());
            QCOMPARE(actionPart(i, "actionTypeCombo")->property("currentIndex").toInt(), 0);
            QVERIFY(!actionPart(i, "actionKeysField")->property("visible").toBool());
            QVERIFY(!actionPart(i, "actionClickCombo")->property("visible").toBool());
            QVERIFY(!actionPart(i, "actionHoldCheck")->property("visible").toBool());
        }
    }

    void actionsTabShowsActionsThatAlreadyExist()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        rig->engine->setAction(0, *Action::fromKeyText(QStringLiteral("ctrl+shift+z"), false));
        Action click;
        click.type = Action::Click;
        click.mouseButton = 0x112; // BTN_MIDDLE
        click.hold = true;
        rig->engine->setAction(2, click);
        QTRY_VERIFY(daemonLink->actionsAvailable());
        selectActionsTab();
        QTRY_COMPARE(actionPart(0, "actionTypeCombo")->property("currentIndex").toInt(), 1);
        QCOMPARE(actionPart(0, "actionKeysField")->property("text").toString(), QStringLiteral("ctrl+shift+z"));
        QVERIFY(actionPart(0, "actionKeysField")->property("visible").toBool());
        QVERIFY(!actionPart(0, "actionHoldCheck")->property("checked").toBool());
        QTRY_COMPARE(actionPart(2, "actionTypeCombo")->property("currentIndex").toInt(), 2);
        QVERIFY(actionPart(2, "actionClickCombo")->property("visible").toBool());
        QCOMPARE(actionPart(2, "actionClickCombo")->property("currentText").toString(), QStringLiteral("Middle"));
        QVERIFY(actionPart(2, "actionHoldCheck")->property("checked").toBool());
    }

    void actionsTabTypingAValidComboSetsTheAction()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->actionsAvailable());
        selectActionsTab();
        QTRY_VERIFY(actionPart(0, "actionTypeCombo"));
        auto *type = actionPart(0, "actionTypeCombo");
        QVERIFY(type->setProperty("currentIndex", 1));
        QMetaObject::invokeMethod(type, "activated", Q_ARG(int, 1));
        QTRY_VERIFY(actionPart(0, "actionKeysField")->property("visible").toBool());
        QVERIFY(rig->engine->bindings().isEmpty()); // nothing yet: no combination typed
        auto *field = actionPart(0, "actionKeysField");
        field->setProperty("text", QStringLiteral("ctrl+z"));
        QMetaObject::invokeMethod(field, "editingFinished");
        QTRY_VERIFY(rig->engine->bindings().get(0).has_value());
        QCOMPARE(rig->engine->bindings().get(0)->keyText(), QStringLiteral("ctrl+z"));
        QVERIFY(actionPart(0, "actionProblem")->property("text").toString().isEmpty());
    }

    void actionsTabRefusesABadComboAndSaysWhy()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->actionsAvailable());
        selectActionsTab();
        QTRY_VERIFY(actionPart(0, "actionTypeCombo"));
        auto *type = actionPart(0, "actionTypeCombo");
        QVERIFY(type->setProperty("currentIndex", 1));
        QMetaObject::invokeMethod(type, "activated", Q_ARG(int, 1));
        auto *field = actionPart(0, "actionKeysField");
        field->setProperty("text", QStringLiteral("ctrl+banana"));
        QMetaObject::invokeMethod(field, "editingFinished");
        QTest::qWait(150);
        QVERIFY(rig->engine->bindings().isEmpty());
        QVERIFY(actionPart(0, "actionProblem")->property("visible").toBool());
        QVERIFY(actionPart(0, "actionProblem")->property("text").toString().contains(QStringLiteral("banana")));
        field->setProperty("text", QStringLiteral("ctrl+x"));
        QMetaObject::invokeMethod(field, "editingFinished");
        QTRY_VERIFY(rig->engine->bindings().get(0).has_value());
        QTRY_VERIFY(!actionPart(0, "actionProblem")->property("visible").toBool());
    }

    void actionsTabClicksAndHoldWork()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->actionsAvailable());
        selectActionsTab();
        QTRY_VERIFY(actionPart(1, "actionTypeCombo"));
        auto *type = actionPart(1, "actionTypeCombo");
        QVERIFY(type->setProperty("currentIndex", 2));
        QMetaObject::invokeMethod(type, "activated", Q_ARG(int, 2));
        QTRY_VERIFY(rig->engine->bindings().get(1).has_value());
        QCOMPARE(rig->engine->bindings().get(1)->type, Action::Click);
        QCOMPARE(rig->engine->bindings().get(1)->mouseButton, 0x110); // BTN_LEFT, the first choice
        // pick the right button
        auto *click = actionPart(1, "actionClickCombo");
        QVERIFY(click->setProperty("currentIndex", 2));
        QMetaObject::invokeMethod(click, "activated", Q_ARG(int, 2));
        QTRY_COMPARE(rig->engine->bindings().get(1)->mouseButton, 0x111); // BTN_RIGHT
        // and hold it
        auto *hold = actionPart(1, "actionHoldCheck");
        QVERIFY(hold->setProperty("checked", true));
        QMetaObject::invokeMethod(hold, "toggled");
        QTRY_VERIFY(rig->engine->bindings().get(1)->hold);
        QCOMPARE(rig->engine->bindings().get(1)->mouseButton, 0x111); // still the right button
    }

    void actionsTabFollowsChangesMadeOutsideIt()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->actionsAvailable());
        selectActionsTab();
        QTRY_VERIFY(actionPart(0, "actionTypeCombo"));
        auto *type = actionPart(0, "actionTypeCombo");
        QVERIFY(type->setProperty("currentIndex", 1)); // the user picks "Press keys" here...
        QMetaObject::invokeMethod(type, "activated", Q_ARG(int, 1));
        auto *field = actionPart(0, "actionKeysField");
        field->setProperty("text", QStringLiteral("ctrl+z"));
        QMetaObject::invokeMethod(field, "editingFinished");
        QTRY_VERIFY(rig->engine->bindings().get(0).has_value());
        QTRY_COMPARE(actionPart(0, "actionTypeCombo")->property("currentIndex").toInt(), 1);
        rig->engine->clearAction(0);                   // ...and someone clears it from the command line
        QTRY_COMPARE(actionPart(0, "actionTypeCombo")->property("currentIndex").toInt(), 0);
        QTRY_VERIFY(!actionPart(0, "actionKeysField")->property("visible").toBool());
        rig->engine->setAction(0, *Action::fromKeyText(QStringLiteral("f6"), false)); // or sets another one
        QTRY_COMPARE(actionPart(0, "actionKeysField")->property("text").toString(), QStringLiteral("f6"));
    }

    void actionsTabRadialMenuIsEditedInADialogAndSentToTheDaemon()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->actionsAvailable());
        selectActionsTab();
        QTRY_VERIFY(actionPart(0, "actionTypeCombo"));
        QQuickItem *row = actionPart(1, "actionTypeCombo")->parentItem();
        while (row && !radialEditorOf(row)) row = row->parentItem();
        QVERIFY(row);
        auto *editor = radialEditorOf(row);
        auto *combo = actionPart(1, "actionTypeCombo");
        // choosing it and cancelling leaves the row as it was
        QVERIFY(combo->setProperty("currentIndex", 6));
        QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 6));
        QTRY_VERIFY(editor->property("visible").toBool());
        QMetaObject::invokeMethod(editor, "close");
        QTRY_VERIFY(!editor->property("visible").toBool());
        QTRY_COMPARE(actionPart(1, "actionTypeCombo")->property("currentIndex").toInt(), 0);
        QVERIFY(combo->setProperty("currentIndex", 6));
        QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 6));
        QTRY_VERIFY(editor->property("visible").toBool());
        QVERIFY(!rig->engine->bindings().get(1).has_value()); // nothing until it is saved
        setRadialSlice(editor, 0, 1, QStringLiteral("ctrl+insert"), QStringLiteral("Copy"));
        setRadialSlice(editor, 2, 5, QStringLiteral("ctrl+a; wait 50; ctrl+c"));
        QMetaObject::invokeMethod(editor, "trySave");
        QTRY_VERIFY(!editor->property("visible").toBool());
        QTRY_VERIFY(rig->engine->bindings().get(1).has_value());
        const Action a = *rig->engine->bindings().get(1);
        QCOMPARE(a.type, Action::Radial);
        QCOMPARE(a.radialSlotCount(), 4);
        QCOMPARE(a.slots.at(0).label, QStringLiteral("Copy"));
        QCOMPARE(a.slots.at(2).action->type, Action::Macro);
        QVERIFY(!a.flick);
        // the row follows the daemon and shows the summary; reopening shows what is there
        QTRY_COMPARE(actionPart(1, "actionTypeCombo")->property("currentIndex").toInt(), 6);
        QTRY_VERIFY(actionPart(1, "actionRadialSummary")->property("text").toString().contains(QStringLiteral("2 of 4")));
        QMetaObject::invokeMethod(actionPart(1, "actionRadialEdit"), "clicked");
        QTRY_VERIFY(editor->property("visible").toBool());
        QCOMPARE(radialPart(editor, 0, "radialKeys")->property("text").toString(), QStringLiteral("ctrl+insert"));
        QCOMPARE(radialPart(editor, 2, "radialMacro")->property("text").toString(), QStringLiteral("ctrl+a; wait 50; ctrl+c"));
        // a mistake is explained and the daemon keeps the old menu
        setRadialSlice(editor, 1, 1, QStringLiteral("ctrl+banana"));
        QMetaObject::invokeMethod(editor, "trySave");
        QTRY_VERIFY(editor->property("problem").toString().contains(QStringLiteral("banana")));
        QVERIFY(editor->property("visible").toBool());
        QCOMPARE(rig->engine->bindings().get(1)->slots.size(), size_t(3));
        QMetaObject::invokeMethod(editor, "close");
        QTRY_VERIFY(!editor->property("visible").toBool());
        QCOMPARE(actionPart(1, "actionTypeCombo")->property("currentIndex").toInt(), 6); // still a radial menu
    }

    void actionsTabScrollRunAndMacroCanBeSetFromTheRows()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->actionsAvailable());
        selectActionsTab();
        QTRY_VERIFY(actionPart(0, "actionTypeCombo"));
        auto pick = [&](int button, int index) {
            auto *combo = actionPart(button, "actionTypeCombo");
            QVERIFY(combo->setProperty("currentIndex", index));
            QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, index));
        };
        // Scroll: the direction and number of notches, and "keep scrolling"
        pick(0, 3);
        QTRY_VERIFY(rig->engine->bindings().get(0).has_value());
        QCOMPARE(rig->engine->bindings().get(0)->type, Action::Scroll);
        QCOMPARE(rig->engine->bindings().get(0)->scrollDirection, int(Action::ScrollDown)); // the first choice shown is "Down" for a scroll
        auto *dir = actionPart(0, "actionScrollDirection");
        QVERIFY(dir->setProperty("currentIndex", 3));
        QMetaObject::invokeMethod(dir, "activated", Q_ARG(int, 3));
        QTRY_COMPARE(rig->engine->bindings().get(0)->scrollDirection, int(Action::ScrollRight));
        auto *notches = actionPart(0, "actionScrollNotches");
        QVERIFY(notches->setProperty("value", 4));
        QMetaObject::invokeMethod(notches, "valueModified");
        QTRY_COMPARE(rig->engine->bindings().get(0)->notches, 4);
        auto *hold = actionPart(0, "actionHoldCheck");
        QVERIFY(hold->property("visible").toBool());
        QVERIFY(hold->setProperty("checked", true));
        QMetaObject::invokeMethod(hold, "toggled");
        QTRY_VERIFY(rig->engine->bindings().get(0)->hold);
        QCOMPARE(rig->engine->bindings().get(0)->notches, 4); // the others stayed
        // Run a command
        pick(1, 4);
        QTRY_VERIFY(actionPart(1, "actionRunField")->property("visible").toBool());
        QVERIFY(!rig->engine->bindings().get(1).has_value()); // nothing typed yet
        QVERIFY(!actionPart(1, "actionHoldCheck")->property("visible").toBool()); // a program has no "hold"
        auto *run = actionPart(1, "actionRunField");
        run->setProperty("text", QStringLiteral("notify-send \"two words\""));
        QMetaObject::invokeMethod(run, "editingFinished");
        QTRY_VERIFY(rig->engine->bindings().get(1).has_value());
        QCOMPARE(rig->engine->bindings().get(1)->program, QStringLiteral("notify-send"));
        QCOMPARE(rig->engine->bindings().get(1)->args, QStringList{QStringLiteral("two words")});
        // a macro
        pick(2, 5);
        QTRY_VERIFY(actionPart(2, "actionMacroField")->property("visible").toBool());
        auto *macro = actionPart(2, "actionMacroField");
        macro->setProperty("text", QStringLiteral("ctrl+a; wait 100; ctrl+c"));
        QMetaObject::invokeMethod(macro, "editingFinished");
        QTRY_VERIFY(rig->engine->bindings().get(2).has_value());
        QCOMPARE(rig->engine->bindings().get(2)->steps.size(), 3);
        // and the rows show them back
        QTRY_COMPARE(actionPart(1, "actionRunField")->property("text").toString(), QStringLiteral("notify-send \"two words\""));
        QTRY_COMPARE(actionPart(2, "actionMacroField")->property("text").toString(), QStringLiteral("ctrl+a; wait 100; ctrl+c"));
        QCOMPARE(actionPart(0, "actionTypeCombo")->property("currentIndex").toInt(), 3);
        QCOMPARE(actionPart(1, "actionTypeCombo")->property("currentIndex").toInt(), 4);
        QCOMPARE(actionPart(2, "actionTypeCombo")->property("currentIndex").toInt(), 5);
    }

    void actionsTabBadCommandsAndMacrosAreRefusedWithAReason()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->actionsAvailable());
        selectActionsTab();
        QTRY_VERIFY(actionPart(0, "actionTypeCombo"));
        auto pick = [&](int button, int index) {
            auto *combo = actionPart(button, "actionTypeCombo");
            QVERIFY(combo->setProperty("currentIndex", index));
            QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, index));
        };
        pick(0, 4);
        auto *run = actionPart(0, "actionRunField");
        run->setProperty("text", QStringLiteral("foo \"bar"));
        QMetaObject::invokeMethod(run, "editingFinished");
        QTRY_VERIFY(actionPart(0, "actionProblem")->property("visible").toBool());
        QVERIFY(actionPart(0, "actionProblem")->property("text").toString().contains(QStringLiteral("quote"), Qt::CaseInsensitive));
        QVERIFY(rig->engine->bindings().isEmpty());
        pick(1, 5);
        QTest::qWait(100);
        QVERIFY(!actionPart(1, "actionProblem")->property("visible").toBool()); // nothing typed yet: no complaint
        auto *macro = actionPart(1, "actionMacroField");
        macro->setProperty("text", QStringLiteral("ctrl+a; ctrl+banana"));
        QMetaObject::invokeMethod(macro, "editingFinished");
        QTRY_VERIFY(actionPart(1, "actionProblem")->property("text").toString().contains(QStringLiteral("banana")));
        QVERIFY(rig->engine->bindings().isEmpty());
    }

    void actionsTabHoldKeepsTheKeys()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        rig->engine->setAction(0, *Action::fromKeyText(QStringLiteral("shift+space"), false));
        QTRY_VERIFY(daemonLink->actionsAvailable());
        selectActionsTab();
        QTRY_COMPARE(actionPart(0, "actionTypeCombo")->property("currentIndex").toInt(), 1);
        auto *hold = actionPart(0, "actionHoldCheck");
        QVERIFY(hold->setProperty("checked", true));
        QMetaObject::invokeMethod(hold, "toggled");
        QTRY_VERIFY(rig->engine->bindings().get(0)->hold);
        QCOMPARE(rig->engine->bindings().get(0)->keyText(), QStringLiteral("shift+space"));
    }

    void actionsTabChoosingNothingClearsTheAction()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        rig->engine->setAction(0, *Action::fromKeyText(QStringLiteral("f5"), false));
        QTRY_VERIFY(daemonLink->actionsAvailable());
        selectActionsTab();
        QTRY_COMPARE(actionPart(0, "actionTypeCombo")->property("currentIndex").toInt(), 1);
        auto *type = actionPart(0, "actionTypeCombo");
        QVERIFY(type->setProperty("currentIndex", 0));
        QMetaObject::invokeMethod(type, "activated", Q_ARG(int, 0));
        QTRY_VERIFY(rig->engine->bindings().isEmpty());
        QTRY_VERIFY(!actionPart(0, "actionKeysField")->property("visible").toBool());
    }

    void actionsTabWarnsAboutButtonsSpacenavdHandlesItself()
    {
        NEED_BUS();
        auto rig = startActionDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->actionsAvailable());
        selectActionsTab();
        // the fixture binds button 1 (a built-in action) and button 2 (a key) in spacenavd; button 0 is free
        QTRY_VERIFY(actionPart(1, "actionSpacenavdNote")->property("visible").toBool());
        QVERIFY(actionPart(2, "actionSpacenavdNote")->property("visible").toBool());
        QVERIFY(!actionPart(0, "actionSpacenavdNote")->property("visible").toBool());
    }

    void actionsTabShowsWhyInputCannotBeSent()
    {
        NEED_BUS();
        struct DeadSender : InputSender {
            bool available() override { return false; }
            QString error() const override { return QStringLiteral("Cannot open /dev/uinput: Permission denied"); }
            void press(int) override {}
            void release(int) override {}
        } dead;
        auto r = std::make_unique<ActionRig>();
        r->svc = QStringLiteral("org.kde.kspacemouse.actionstab%1").arg(QCoreApplication::applicationPid());
        r->dbus = std::make_unique<DaemonDBus>(core);
        r->engine = std::make_unique<ActionEngine>(core, &dead);
        r->engine->setSettingsPath(r->dir.filePath(QStringLiteral("actions.json")));
        r->dbus->setActionEngine(r->engine.get());
        QVERIFY(r->dbus->registerOn(QDBusConnection::sessionBus(), r->svc));
        daemonLink->setService(r->svc);
        daemonLink->start();
        QTRY_VERIFY(daemonLink->actionsAvailable());
        r->engine->setAction(0, *Action::fromKeyText(QStringLiteral("a"), false));
        selectActionsTab();
        QVERIFY(!byName("actionsErrorMessage")->property("visible").toBool());
        Q_EMIT core->rawButton(0, true); // a press that cannot be sent
        QTRY_VERIFY(byName("actionsErrorMessage")->property("visible").toBool());
        QVERIFY(byName("actionsErrorMessage")->property("text").toString().contains(QStringLiteral("uinput")));
    }

    // ---- Bridge tab ----
    std::unique_ptr<BridgeRig> startBridgeDaemon(bool withBridge = true)
    {
        auto r = std::make_unique<BridgeRig>();
        r->svc = QStringLiteral("org.kde.kspacemouse.bridgetab%1").arg(QCoreApplication::applicationPid());
        r->dbus = std::make_unique<DaemonDBus>(core);
        if (withBridge) {
            r->bridge = std::make_unique<BridgeService>(core);
            r->bridge->setSettingsPath(r->dir.filePath(QStringLiteral("bridge.json")));
            r->bridge->setCertificateDir(r->dir.filePath(QStringLiteral("certs")));
            r->bridge->setListenAddress(QHostAddress::LocalHost, 0);
            r->bridge->load();
            r->dbus->setBridgeService(r->bridge.get());
        }
        if (!r->dbus->registerOn(QDBusConnection::sessionBus(), r->svc)) return nullptr;
        daemonLink->setService(r->svc);
        daemonLink->start();
        return r;
    }
    void selectBridgeTab()
    {
        auto *tabs = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs"));
        QVERIFY(tabs->setProperty("currentIndex", 7));
        QTest::qWait(100);
    }
    QQuickItem *editorItem(const char *editor, const QString &part, int i = -1)
    {
        auto *e = byName(editor);
        if (!e) return nullptr;
        if (i < 0) return e->findChild<QQuickItem *>(QString::fromLatin1(editor) + part);
        QQuickItem *row = nullptr;
        QMetaObject::invokeMethod(e->findChild<QQuickItem *>(QString::fromLatin1(editor) + QStringLiteral("Rows")), "itemAt", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, i));
        return row;
    }
    void flipSwitch(QQuickItem *sw, bool on)
    {
        QVERIFY(sw);
        QVERIFY(sw->setProperty("checked", on));
        QMetaObject::invokeMethod(sw, "toggled");
    }

    // ---- Gamepad tab ----
    std::unique_ptr<JoystickRig> startJoystickDaemon(bool withJoystick = true)
    {
        auto r = std::make_unique<JoystickRig>();
        r->svc = QStringLiteral("org.kde.kspacemouse.gamepadtab%1").arg(QCoreApplication::applicationPid());
        r->engine.setStorePath(r->dir.filePath(QStringLiteral("profiles.json")));
        r->dbus = std::make_unique<DaemonDBus>(core);
        if (withJoystick) {
            r->manager = std::make_unique<JoystickManager>(core, &r->engine, &r->joy);
            r->manager->setSettingsPath(r->dir.filePath(QStringLiteral("joystick.json")));
            r->manager->load();
            r->dbus->setJoystickManager(r->manager.get());
        }
        if (!r->dbus->registerOn(QDBusConnection::sessionBus(), r->svc)) return nullptr;
        daemonLink->setService(r->svc);
        daemonLink->start();
        return r;
    }
    void selectGamepadTab()
    {
        auto *tabs = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs"));
        QVERIFY(tabs->setProperty("currentIndex", 9));
        QTest::qWait(100);
    }
    void typeInto(const char *field, const QString &text)
    {
        auto *f = byName(field);
        QVERIFY(f);
        QVERIFY(f->setProperty("text", text));
        QMetaObject::invokeMethod(f, "textEdited");
    }

    void gamepadTabSaysSoWhenTheDaemonIsNotRunning()
    {
        selectGamepadTab();
        QVERIFY(byName("gamepadPage"));
        QTRY_VERIFY(byName("gamepadDaemonMissing")->property("visible").toBool());
        QVERIFY(!byName("gamepadSwitch")->property("enabled").toBool());
        QVERIFY(!byName("gamepadApplyIdentity")->property("enabled").toBool());
        QVERIFY(!byName("gamepadLiveNote")->property("visible").toBool());
        QVERIFY(!byName("gamepadUnavailable")->property("visible").toBool()); // one explanation, not two
    }

    void gamepadTabSaysSoWhenTheDaemonHasNoJoystick()
    {
        NEED_BUS();
        auto rig = startJoystickDaemon(false);
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->isRunning());
        selectGamepadTab();
        QTRY_VERIFY(byName("gamepadUnavailable")->property("visible").toBool());
        QVERIFY(!byName("gamepadDaemonMissing")->property("visible").toBool());
        QVERIFY(!byName("gamepadSwitch")->property("enabled").toBool());
    }

    void gamepadTabShowsWhatTheDaemonHasAndSaysItsChangesDoNotWaitForApply()
    {
        NEED_BUS();
        auto rig = startJoystickDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->joystickAvailable());
        selectGamepadTab();
        QTRY_COMPARE(byName("gamepadVendorField")->property("text").toString(), QStringLiteral("046d"));
        QCOMPARE(byName("gamepadProductField")->property("text").toString(), QStringLiteral("c214"));
        QCOMPARE(byName("gamepadNameField")->property("text").toString(), JoystickIdentity().name);
        QCOMPARE(byName("gamepadButtonsSpin")->property("value").toInt(), 12);
        QCOMPARE(byName("gamepadPresetCombo")->property("currentIndex").toInt(), 0); // Logitech Attack 3
        QVERIFY(byName("gamepadSwitch")->property("checked").toBool());
        QVERIFY(byName("gamepadSwitch")->property("enabled").toBool());
        QVERIFY(byName("gamepadLiveNote")->property("visible").toBool());
        QVERIFY(byName("gamepadLiveNote")->property("text").toString().contains(QStringLiteral("Apply")));
        QVERIFY(!byName("gamepadApplyIdentity")->property("enabled").toBool()); // nothing to apply yet
        QVERIFY(!byName("gamepadError")->property("visible").toBool());
    }

    void gamepadSwitchReachesTheDaemonAndTheStatusFollows()
    {
        NEED_BUS();
        auto rig = startJoystickDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->joystickAvailable());
        selectGamepadTab();
        QVERIFY(byName("gamepadStatus")->property("text").toString().contains(QStringLiteral("Ready")));
        auto *sw = byName("gamepadSwitch");
        QVERIFY(sw->setProperty("checked", false));
        QMetaObject::invokeMethod(sw, "toggled");
        QTRY_VERIFY(!rig->manager->allowed());
        QTRY_VERIFY(byName("gamepadStatus")->property("text").toString().contains(QStringLiteral("Off")));
        QVERIFY(sw->setProperty("checked", true));
        QMetaObject::invokeMethod(sw, "toggled");
        QTRY_VERIFY(rig->manager->allowed());
    }

    void gamepadStatusSaysWhenTheJoystickIsOn()
    {
        NEED_BUS();
        auto rig = startJoystickDaemon();
        QVERIFY(rig);
        Profile p;
        p.id = QStringLiteral("game");
        p.name = QStringLiteral("Game");
        p.appIds = {QStringLiteral("game")};
        p.joystick.enabled = true;
        QVERIFY(rig->engine.setProfiles(ProfileSet{{p}, {}}));
        QTRY_VERIFY(daemonLink->joystickAvailable());
        selectGamepadTab();
        rig->engine.setActiveWindow({QStringLiteral("game"), QString(), QString()});
        QTRY_VERIFY(byName("gamepadStatus")->property("text").toString().contains(QStringLiteral("On now")));
        rig->engine.setActiveWindow({QStringLiteral("other"), QString(), QString()});
        QTRY_VERIFY(byName("gamepadStatus")->property("text").toString().contains(QStringLiteral("Ready")));
    }

    void gamepadPresetFillsTheFieldsAndUseThisIdentityReachesTheDaemon()
    {
        NEED_BUS();
        auto rig = startJoystickDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->joystickAvailable());
        selectGamepadTab();
        auto *combo = byName("gamepadPresetCombo");
        QVERIFY(combo->setProperty("currentIndex", 2)); // Thrustmaster T.16000M
        QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 2));
        QCOMPARE(byName("gamepadVendorField")->property("text").toString(), QStringLiteral("044f"));
        QCOMPARE(byName("gamepadProductField")->property("text").toString(), QStringLiteral("b10a"));
        QVERIFY(byName("gamepadNameField")->property("text").toString().contains(QStringLiteral("T.16000M")));
        QTRY_VERIFY(byName("gamepadApplyIdentity")->property("enabled").toBool());
        QVERIFY(byName("gamepadRevertIdentity")->property("enabled").toBool());
        QMetaObject::invokeMethod(byName("gamepadApplyIdentity"), "clicked");
        QTRY_COMPARE(int(rig->manager->identity().vendor), 0x044f);
        QCOMPARE(int(rig->manager->identity().product), 0xb10a);
        QTRY_VERIFY(!byName("gamepadApplyIdentity")->property("enabled").toBool()); // applied: nothing left to apply
        QCOMPARE(byName("gamepadPresetCombo")->property("currentIndex").toInt(), 2);
    }

    void gamepadCustomIdentityComesFromTheFieldsAndShowsAsCustom()
    {
        NEED_BUS();
        auto rig = startJoystickDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->joystickAvailable());
        selectGamepadTab();
        typeInto("gamepadNameField", QStringLiteral("My Stick"));
        typeInto("gamepadVendorField", QStringLiteral("1234"));
        typeInto("gamepadProductField", QStringLiteral("ABCD"));
        auto *spin = byName("gamepadButtonsSpin");
        QVERIFY(spin->setProperty("value", 20));
        QMetaObject::invokeMethod(spin, "valueModified");
        QCOMPARE(byName("gamepadPresetCombo")->property("currentIndex").toInt(), 3); // Custom
        QTRY_VERIFY(byName("gamepadApplyIdentity")->property("enabled").toBool());
        QMetaObject::invokeMethod(byName("gamepadApplyIdentity"), "clicked");
        QTRY_COMPARE(rig->manager->identity().name, QStringLiteral("My Stick"));
        QCOMPARE(int(rig->manager->identity().vendor), 0x1234);
        QCOMPARE(int(rig->manager->identity().product), 0xabcd);
        QCOMPARE(rig->manager->identity().buttons, 20);
        QTRY_COMPARE(byName("gamepadProductField")->property("text").toString(), QStringLiteral("abcd")); // as the daemon has it
    }

    void gamepadAnyOneFieldChangedIsEnoughToApply()
    {
        NEED_BUS();
        auto rig = startJoystickDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->joystickAvailable());
        selectGamepadTab();
        QVERIFY(!byName("gamepadApplyIdentity")->property("enabled").toBool());
        typeInto("gamepadProductField", QStringLiteral("c215")); // only the product
        QTRY_VERIFY(byName("gamepadApplyIdentity")->property("enabled").toBool());
        typeInto("gamepadProductField", QStringLiteral("c214")); // and back
        QTRY_VERIFY(!byName("gamepadApplyIdentity")->property("enabled").toBool());
        auto *spin = byName("gamepadButtonsSpin");
        QVERIFY(spin->setProperty("value", 13)); // only the button count
        QMetaObject::invokeMethod(spin, "valueModified");
        QTRY_VERIFY(byName("gamepadApplyIdentity")->property("enabled").toBool());
        QVERIFY(spin->setProperty("value", 12));
        QTRY_VERIFY(!byName("gamepadApplyIdentity")->property("enabled").toBool());
        typeInto("gamepadVendorField", QStringLiteral("046e")); // only the vendor
        QTRY_VERIFY(byName("gamepadApplyIdentity")->property("enabled").toBool());
    }

    void gamepadRefusesABadNumberOrABlankName()
    {
        NEED_BUS();
        auto rig = startJoystickDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->joystickAvailable());
        selectGamepadTab();
        typeInto("gamepadVendorField", QStringLiteral("zzzz"));
        QVERIFY(!byName("gamepadApplyIdentity")->property("enabled").toBool());
        QCOMPARE(byName("gamepadVendorField")->property("maximumLength").toInt(), 4); // five digits cannot be typed at all
        typeInto("gamepadVendorField", QStringLiteral("0"));
        typeInto("gamepadProductField", QString());
        QVERIFY(!byName("gamepadApplyIdentity")->property("enabled").toBool());
        typeInto("gamepadProductField", QStringLiteral("1"));
        QTRY_VERIFY(byName("gamepadApplyIdentity")->property("enabled").toBool());
        typeInto("gamepadNameField", QStringLiteral("   "));
        QVERIFY(!byName("gamepadApplyIdentity")->property("enabled").toBool());
    }

    void gamepadEditsSurviveTheDaemonChangingAndUndoPutsTheDaemonsBack()
    {
        NEED_BUS();
        auto rig = startJoystickDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->joystickAvailable());
        selectGamepadTab();
        typeInto("gamepadNameField", QStringLiteral("Half typed"));
        rig->manager->setAllowed(false); // the daemon changes something else meanwhile
        QTRY_VERIFY(!daemonLink->joystickAllowed());
        QCOMPARE(byName("gamepadNameField")->property("text").toString(), QStringLiteral("Half typed"));
        QMetaObject::invokeMethod(byName("gamepadRevertIdentity"), "clicked");
        QCOMPARE(byName("gamepadNameField")->property("text").toString(), JoystickIdentity().name);
        QVERIFY(!byName("gamepadRevertIdentity")->property("enabled").toBool());
    }

    void gamepadShowsTheDevicesError()
    {
        NEED_BUS();
        auto rig = startJoystickDaemon();
        QVERIFY(rig);
        Profile p;
        p.id = QStringLiteral("game");
        p.name = QStringLiteral("Game");
        p.appIds = {QStringLiteral("game")};
        p.joystick.enabled = true;
        QVERIFY(rig->engine.setProfiles(ProfileSet{{p}, {}}));
        QTRY_VERIFY(daemonLink->joystickAvailable());
        selectGamepadTab();
        QVERIFY(!byName("gamepadError")->property("visible").toBool());
        rig->joy.ok = false;
        rig->engine.setActiveWindow({QStringLiteral("game"), QString(), QString()});
        QTRY_VERIFY(byName("gamepadError")->property("visible").toBool());
        QCOMPARE(byName("gamepadError")->property("text").toString(), rig->joy.why);
    }

    void gamepadSaysWhenNoProfileUsesTheJoystickYet()
    {
        NEED_BUS();
        auto rig = startJoystickDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->joystickAvailable());
        selectGamepadTab();
        QCOMPARE(profilesModel->joystickProfileCount(), 0);
        QVERIFY(byName("gamepadNoProfile")->property("visible").toBool());
        profilesModel->setCurrent(0);
        profilesModel->setJoystickEnabled(true);
        QTRY_VERIFY(!byName("gamepadNoProfile")->property("visible").toBool());
        rig->manager->setAllowed(false); // off altogether: the hint would be beside the point
        profilesModel->setJoystickEnabled(false);
        QTRY_VERIFY(!byName("gamepadNoProfile")->property("visible").toBool());
    }

    void gamepadWarnsAboutGrabOnlyWhenItMattersAndIsOff()
    {
        NEED_BUS();
        auto rig = startJoystickDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->joystickAvailable());
        selectGamepadTab();
        QVERIFY(model->grab()); // the fixture starts with it on
        QVERIFY(!byName("gamepadGrabWarning")->property("visible").toBool());
        model->setGrab(false);
        QVERIFY(!byName("gamepadGrabWarning")->property("visible").toBool()); // no profile uses the joystick: nothing to warn about
        profilesModel->setCurrent(0);
        profilesModel->setJoystickEnabled(true);
        QTRY_VERIFY(byName("gamepadGrabWarning")->property("visible").toBool());
        QVERIFY(byName("gamepadGrabWarning")->property("text").toString().contains(QStringLiteral("Device")));
        model->setGrab(true);
        QTRY_VERIFY(!byName("gamepadGrabWarning")->property("visible").toBool());
    }

    // ---- Profiles tab: the virtual joystick ----
    QQuickItem *joystickButtonCheck(int i)
    {
        QQuickItem *item = nullptr;
        QMetaObject::invokeMethod(byName("joystickButtonChecks"), "itemAt", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, i));
        return item;
    }

    void profilesTabSwitchesTheJoystickPerProfileAndShowsItsButtonsOnlyWhenOn()
    {
        selectProfilesTab();
        profilesModel->setCurrent(0);
        auto *check = byName("joystickEnabledCheck");
        QVERIFY(check);
        QVERIFY(!check->property("checked").toBool());
        QTRY_VERIFY(!joystickButtonCheck(0) || !joystickButtonCheck(0)->property("visible").toBool());
        QVERIFY(check->setProperty("checked", true));
        QMetaObject::invokeMethod(check, "toggled");
        QTRY_VERIFY(profilesModel->joystickEnabled());
        QVERIFY(profilesModel->isDirty()); // saved with Apply, like the rest of the profile
        QTRY_COMPARE(byName("joystickButtonChecks")->property("count").toInt(), 3);
        for (int i = 0; i < 3; ++i) {
            QVERIFY(joystickButtonCheck(i)->property("visible").toBool());
            QVERIFY(joystickButtonCheck(i)->property("checked").toBool()); // every button by default
        }
        profilesModel->setCurrent(1); // another profile: untouched
        QTRY_VERIFY(!check->property("checked").toBool());
        profilesModel->setCurrent(0);
        QTRY_VERIFY(check->property("checked").toBool());
    }

    void profilesTabLetsAButtonKeepItsAction()
    {
        selectProfilesTab();
        profilesModel->setCurrent(1);
        profilesModel->setJoystickEnabled(true);
        QTRY_VERIFY(joystickButtonCheck(1)->property("visible").toBool());
        auto *box = joystickButtonCheck(1);
        QVERIFY(box->setProperty("checked", false));
        QMetaObject::invokeMethod(box, "toggled");
        QTRY_VERIFY(!profilesModel->joystickButtonOwned(1));
        QVERIFY(profilesModel->joystickButtonOwned(0));
        QVERIFY(joystickButtonCheck(0)->property("checked").toBool());
        profilesModel->setCurrent(0); // the other profile still has every button
        QTRY_VERIFY(profilesModel->joystickButtonOwned(1));
        profilesModel->setCurrent(1);
        QTRY_VERIFY(!joystickButtonCheck(1)->property("checked").toBool()); // and coming back shows it left out
        profilesModel->setJoystickButtonOwned(1, true); // changed from outside the page: the box follows
        QTRY_VERIFY(joystickButtonCheck(1)->property("checked").toBool());
    }

    void bridgeTabSaysSoWhenTheDaemonIsNotRunning()
    {
        selectBridgeTab();
        QVERIFY(byName("bridgePage"));
        QTRY_VERIFY(byName("bridgeDaemonMissing")->property("visible").toBool());
        QVERIFY(!byName("bridgeSwitch")->property("enabled").toBool());
        // Quit from the tray leaves the daemon stopped, so the warning must offer a way back.
        QVERIFY(view->rootObject()->findChild<QObject *>(QStringLiteral("bridgeStartDaemon"))); // an Action, not an Item
    }

    void bridgeTabOffersToOpenTheSupportedWebApps()
    {
        selectBridgeTab();
        QVERIFY(byName("bridgePage"));
        QVERIFY(byName("openOnshapeButton"));
        QVERIFY(byName("openDriftLockButton"));
        QVERIFY(byName("openAppsNote")); // reminds to accept the certificate first
    }

    void bridgeTabSaysAtTheTopThatItsChangesDoNotWaitForApply()
    {
        NEED_BUS();
        QVERIFY(!byName("bridgeLiveNote")->property("visible").toBool()); // nothing to say without a daemon
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        QTRY_VERIFY(byName("bridgeLiveNote")->property("visible").toBool());
        QVERIFY(byName("bridgeLiveNote")->property("text").toString().contains(QStringLiteral("Apply")));
    }

    void bridgeTabKeepsTheRarelyUsedAllowListsFoldedAwayUntilAsked()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        QVERIFY(byName("allowedToggle"));
        QVERIFY(!byName("originsEditor")->property("visible").toBool());
        QVERIFY(!byName("clientsEditor")->property("visible").toBool());
        QVERIFY(!byName("restoreAllowedButton")->property("visible").toBool());
        QVERIFY(byName("bridgeSwitch")->property("visible").toBool()); // the everyday controls stay in view
        QVERIFY(byName("resetSpeedsButton")->property("visible").toBool());
        QVERIFY(byName("bridgePanSlider")->property("visible").toBool());
        QVERIFY(byName("bridgeStatus")->property("visible").toBool());
        QMetaObject::invokeMethod(byName("allowedToggle"), "toggle");
        QTRY_VERIFY(byName("originsEditor")->property("visible").toBool());
        QVERIFY(byName("clientsEditor")->property("visible").toBool());
        QVERIFY(byName("restoreAllowedButton")->property("visible").toBool());
        QMetaObject::invokeMethod(byName("allowedToggle"), "toggle");
        QTRY_VERIFY(!byName("originsEditor")->property("visible").toBool());
    }

    void bridgeTabSaysSoWhenTheDaemonHasNoBridge()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon(false);
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->isRunning());
        selectBridgeTab();
        QTRY_VERIFY(byName("bridgeUnavailable")->property("visible").toBool());
        QVERIFY(!byName("bridgeDaemonMissing")->property("visible").toBool());
        QVERIFY(!byName("bridgeSwitch")->property("enabled").toBool());
    }

    void bridgeTabStartsOffAndTurnsOnFromTheSwitch()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        auto *sw = byName("bridgeSwitch");
        QTRY_VERIFY(sw->property("enabled").toBool());
        QVERIFY(!sw->property("checked").toBool());
        QVERIFY(byName("bridgeStatus")->property("text").toString().contains(QStringLiteral("Off")));
        QVERIFY(!byName("bridgeCertHint")->property("visible").toBool());

        flipSwitch(sw, true);
        QTRY_VERIFY(rig->bridge->enabled());
        QTRY_VERIFY(byName("bridgeStatus")->property("text").toString().contains(QStringLiteral("Ready")));
        QVERIFY(byName("bridgeStatus")->property("text").toString().contains(QStringLiteral("no web page")));
        QVERIFY(sw->property("checked").toBool());
        QVERIFY(byName("bridgeCertHint")->property("visible").toBool());
        QVERIFY(byName("bridgeCertHint")->property("text").toString().contains(rig->bridge->url()));
        QVERIFY(byName("openCertButton")->property("enabled").toBool());

        flipSwitch(sw, false);
        QTRY_VERIFY(!rig->bridge->enabled());
        QTRY_VERIFY(byName("bridgeStatus")->property("text").toString().contains(QStringLiteral("Off")));
        QVERIFY(!byName("bridgeCertHint")->property("visible").toBool());
    }

    void bridgeTabExplainsAFailureToStart()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        qputenv("KSPACEMOUSE_OPENSSL", "/nonexistent/openssl");
        rig->bridge->setEnabled(true);
        qunsetenv("KSPACEMOUSE_OPENSSL");
        QTRY_VERIFY(byName("bridgeErrorMessage")->property("visible").toBool());
        QVERIFY(byName("bridgeErrorMessage")->property("text").toString().contains(QStringLiteral("openssl")));
        QVERIFY(byName("bridgeSwitch")->property("checked").toBool()); // still what the user asked for
        QVERIFY(!byName("openCertButton")->property("enabled").toBool());
    }

    void bridgeTabListsTheConnectedPages()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        rig->bridge->setEnabled(true);
        Browser b(QStringLiteral("https://driftlock.online"));
        b.open(rig->bridge->port());
        QTRY_VERIFY(byName("bridgeStatus")->property("text").toString().contains(QStringLiteral("DRIFT//LOCK")));
        b.ws.close();
        QTRY_VERIFY(!byName("bridgeStatus")->property("text").toString().contains(QStringLiteral("DRIFT//LOCK")));
    }

    void bridgeTabShowsAndEditsTheAllowedWebsites()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        const QStringList defaults = BridgeService::defaultOrigins();
        QTRY_COMPARE(byName("originsEditor")->property("count").toInt(), int(defaults.size()));

        // remove one from the middle: the right one must go
        QStringList expected = defaults;
        expected.removeAt(2);
        auto *remove = editorItem("originsEditor", QString(), 2)->findChild<QQuickItem *>(QStringLiteral("removeButton"));
        QVERIFY(remove);
        QMetaObject::invokeMethod(remove, "clicked");
        QTRY_COMPARE(rig->bridge->allowedOrigins(), expected);
        QTRY_COMPARE(byName("originsEditor")->property("count").toInt(), int(defaults.size() - 1));

        // add a valid one
        auto *field = editorItem("originsEditor", QStringLiteral("Field"));
        auto *add = editorItem("originsEditor", QStringLiteral("AddButton"));
        QVERIFY(field && add);
        QVERIFY(!add->property("enabled").toBool()); // nothing typed yet
        field->setProperty("text", QStringLiteral("https://my.cad.example"));
        QVERIFY(add->property("enabled").toBool());
        QMetaObject::invokeMethod(add, "clicked");
        QTRY_VERIFY(rig->bridge->allowedOrigins().contains(QStringLiteral("https://my.cad.example")));
        QCOMPARE(field->property("text").toString(), QString()); // cleared after adding
    }

    void bridgeTabRefusesNonsenseWebsitesBeforeSendingThem()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        auto *field = editorItem("originsEditor", QStringLiteral("Field"));
        auto *add = editorItem("originsEditor", QStringLiteral("AddButton"));
        for (const QString &bad : {QStringLiteral("*"), QStringLiteral("http://x.example"), QStringLiteral("https://x.example/path"), QStringLiteral("x.example"), QStringLiteral("https://")}) {
            field->setProperty("text", bad);
            QVERIFY2(!add->property("enabled").toBool(), qPrintable(bad));
            QVERIFY2(!editorItem("originsEditor", QStringLiteral("Problem"))->property("text").toString().isEmpty(), qPrintable(bad));
        }
        field->setProperty("text", QStringLiteral("https://cad.onshape.com")); // already there
        QVERIFY(!add->property("enabled").toBool());
        QCOMPARE(rig->bridge->allowedOrigins(), BridgeService::defaultOrigins());
    }

    void bridgeTabEditsTheAllowedApps()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        QTRY_COMPARE(byName("clientsEditor")->property("count").toInt(), int(BridgeService::defaultClients().size()));
        auto *field = editorItem("clientsEditor", QStringLiteral("Field"));
        auto *add = editorItem("clientsEditor", QStringLiteral("AddButton"));
        field->setProperty("text", QStringLiteral("My CAD"));
        QMetaObject::invokeMethod(add, "clicked");
        QTRY_VERIFY(rig->bridge->allowedClients().contains(QStringLiteral("My CAD")));
        QTRY_COMPARE(byName("clientsEditor")->property("count").toInt(), int(BridgeService::defaultClients().size() + 1)); // the page has caught up
        field->setProperty("text", QStringLiteral("My CAD"));
        QVERIFY(!add->property("enabled").toBool()); // no duplicates
        field->setProperty("text", QString(80, QLatin1Char('x')));
        QVERIFY(!add->property("enabled").toBool()); // too long
    }

    void bridgeTabHasSpeedSlidersThatReachTheDaemon()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        for (const char *name : {"bridgePanSlider", "bridgeTurnSlider", "bridgeZoomSlider"}) {
            auto *sl = byName(name);
            QVERIFY2(sl, name);
            QCOMPARE(sl->property("value").toDouble(), 1.0);
            QVERIFY(sl->property("enabled").toBool());
        }
        auto *pan = byName("bridgePanSlider");
        QVERIFY(pan->setProperty("value", 0.4));
        QMetaObject::invokeMethod(pan, "moved");
        QTRY_COMPARE(rig->bridge->feel().pan, 0.4);
        QTRY_VERIFY(std::abs(byName("bridgePanSlider")->property("value").toDouble() - 0.4) < 1e-9); // follows the daemon
        auto *turn = byName("bridgeTurnSlider");
        QVERIFY(turn->setProperty("value", 2.0));
        QMetaObject::invokeMethod(turn, "moved");
        QTRY_COMPARE(rig->bridge->feel().turn, 2.0);
        QCOMPARE(rig->bridge->feel().pan, 0.4); // the others are untouched

        auto *zoom = byName("bridgeZoomSlider");
        QVERIFY(zoom->setProperty("value", 3.0));
        QMetaObject::invokeMethod(zoom, "moved");
        QTRY_COMPARE(rig->bridge->feel().zoom, 3.0);
        QMetaObject::invokeMethod(byName("resetSpeedsButton"), "clicked");
        QTRY_COMPARE(rig->bridge->feel().pan, 1.0);
        QCOMPARE(rig->bridge->feel().turn, 1.0);
        QCOMPARE(rig->bridge->feel().zoom, 1.0);
    }

    void bridgeTabHasResponseSlidersThatReachTheDaemon()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        auto *dz = byName("bridgeDeadZoneSlider");
        auto *curve = byName("bridgeCurveSlider");
        QVERIFY(dz && curve);
        QCOMPARE(dz->property("value").toDouble(), 0.0);
        QCOMPARE(curve->property("value").toDouble(), 1.0);
        QVERIFY(dz->setProperty("value", 20.0));
        QMetaObject::invokeMethod(dz, "moved");
        QTRY_COMPARE(rig->bridge->baseResponse().deadZone, 20.0);
        QTRY_VERIFY(std::abs(byName("bridgeDeadZoneSlider")->property("value").toDouble() - 20.0) < 1e-9); // follows the daemon
        QVERIFY(curve->setProperty("value", 1.7));
        QMetaObject::invokeMethod(curve, "moved");
        QTRY_COMPARE(rig->bridge->baseResponse().curve, 1.7);
        QCOMPARE(rig->bridge->baseResponse().deadZone, 20.0); // the other is untouched
        QMetaObject::invokeMethod(byName("resetResponseButton"), "clicked");
        QTRY_COMPARE(rig->bridge->baseResponse().curve, 1.0);
        QCOMPARE(rig->bridge->baseResponse().deadZone, 0.0);
    }

    void bridgeTabResponseSlidersAreDisabledWithoutABridge()
    {
        selectBridgeTab();
        QVERIFY(!byName("bridgeDeadZoneSlider")->property("enabled").toBool());
        QVERIFY(!byName("bridgeCurveSlider")->property("enabled").toBool());
    }

    void bridgeTabSpeedSlidersAreDisabledWithoutABridge()
    {
        selectBridgeTab();
        QVERIFY(!byName("bridgePanSlider")->property("enabled").toBool());
    }

    // ---- Bridge tab: buttons that run the application's commands ----
    QQuickItem *commandCombo(int button)
    {
        QQuickItem *row = nullptr;
        QMetaObject::invokeMethod(byName("bridgeButtonRows"), "itemAt", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, button));
        return row ? row->findChild<QQuickItem *>(QStringLiteral("buttonCommandCombo")) : nullptr;
    }
    void choose(QQuickItem *combo, int index)
    {
        QVERIFY(combo);
        QVERIFY(combo->setProperty("currentIndex", index));
        QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, index));
    }
    /// A rig with an Onshape-like page that registered its commands (so the daemon remembers them) and then left.
    void teachTheBridgeOnshapesCommands(BridgeRig &rig)
    {
        rig.bridge->setEnabled(true);
        Browser page(QStringLiteral("https://cad.onshape.com"));
        page.name = QStringLiteral("Onshape");
        page.commands = sampleCommands();
        page.open(rig.bridge->port());
        QTRY_VERIFY(rig.bridge->commands().contains(QStringLiteral("Onshape")));
        page.ws.close();
        QTRY_COMPARE(rig.bridge->clientCount(), 0);
    }

    void bridgeTabButtonsExplainWhatToDoBeforeAnyApplicationHasBeenSeen()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        QVERIFY(byName("buttonsHint")->property("visible").toBool());
        QVERIFY(!byName("buttonAppCombo")->property("visible").toBool());
    }

    void bridgeTabButtonsListTheApplicationsContextsAndCommands()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        teachTheBridgeOnshapesCommands(*rig);
        QTRY_VERIFY(!byName("buttonsHint")->property("visible").toBool());
        QCOMPARE(byName("buttonAppCombo")->property("count").toInt(), 1);
        QCOMPARE(byName("buttonAppCombo")->property("currentText").toString(), QStringLiteral("Onshape"));
        QCOMPARE(byName("buttonSetCombo")->property("count").toInt(), 2);                      // Sketch, Part Studio
        QCOMPARE(byName("buttonSetCombo")->property("currentText").toString(), QStringLiteral("Part Studio")); // the page's own active context
        QVERIFY(commandCombo(0) && commandCombo(1));
        QCOMPARE(commandCombo(0)->property("count").toInt(), 1 + 3); // the default plus Line, Extrude, Fillet
        QCOMPARE(commandCombo(0)->property("currentIndex").toInt(), 0);
    }

    void bridgeTabChoosingACommandBindsTheButtonAndChoosingTheDefaultUnbindsIt()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        teachTheBridgeOnshapesCommands(*rig);
        QTRY_VERIFY(commandCombo(1));
        QTRY_VERIFY(commandCombo(1)->property("count").toInt() == 4);
        // the context's own commands come first: 1 Extrude, 2 Fillet, then the others as "Category: Label" (3 Sketch: Line)
        choose(commandCombo(1), 2);
        QTRY_VERIFY(rig->bridge->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 1).has_value());
        const auto b = *rig->bridge->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 1);
        QCOMPARE(b.category, QStringLiteral("Part Studio"));
        QCOMPARE(b.baseId, QStringLiteral("fillet"));
        QVERIFY(!rig->bridge->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0)); // the other button is untouched
        QTRY_COMPARE(commandCombo(1)->property("currentIndex").toInt(), 2); // and the page shows it from the daemon's answer

        choose(commandCombo(1), 0);
        QTRY_VERIFY(rig->bridge->buttonBindings().isEmpty());
    }

    void bridgeTabEachContextHasItsOwnButtons()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        teachTheBridgeOnshapesCommands(*rig);
        QTRY_VERIFY(commandCombo(0) && commandCombo(0)->property("count").toInt() == 4);
        choose(commandCombo(0), 1); // Part Studio context: Extrude (its own commands are listed first)
        QTRY_VERIFY(rig->bridge->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0).has_value());
        auto *sets = byName("buttonSetCombo");
        QVERIFY(sets->setProperty("currentIndex", 0)); // Sketch
        QMetaObject::invokeMethod(sets, "activated", Q_ARG(int, 0));
        QTRY_COMPARE(commandCombo(0)->property("currentIndex").toInt(), 0); // nothing bound there
        choose(commandCombo(0), 1); // Sketch: Line
        QTRY_VERIFY(rig->bridge->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Sketch"), 0).has_value());
        QCOMPARE(rig->bridge->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0)->baseId, QStringLiteral("extrude")); // still there
    }

    void bridgeTabOffersTheSuggestedButtonsOnlyWhereThereAreSome()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        rig->bridge->setEnabled(true);
        {   // an application we have no suggestions for
            Browser other(QStringLiteral("https://driftlock.online"));
            other.commands = sampleOnshapeCommands();
            other.open(rig->bridge->port());
            QTRY_VERIFY(rig->bridge->commands().contains(QStringLiteral("DRIFT//LOCK")));
            other.ws.close();
            QTRY_COMPARE(rig->bridge->clientCount(), 0);
        }
        QTRY_VERIFY(byName("buttonAppCombo")->property("count").toInt() >= 1);
        QVERIFY(!byName("useSuggestedButton")->property("visible").toBool()); // DRIFT//LOCK is the only one so far
        {
            Browser page(QStringLiteral("https://cad.onshape.com"));
            page.name = QStringLiteral("Onshape");
            page.commands = sampleOnshapeCommands();
            page.open(rig->bridge->port());
            QTRY_VERIFY(rig->bridge->commands().contains(QStringLiteral("Onshape")));
            page.ws.close();
            QTRY_COMPARE(rig->bridge->clientCount(), 0);
        }
        QTRY_COMPARE(byName("buttonAppCombo")->property("count").toInt(), 2);
        // pick Onshape in the application list (apps are listed alphabetically: DRIFT//LOCK, Onshape)
        auto *apps = byName("buttonAppCombo");
        QVERIFY(apps->setProperty("currentIndex", 1));
        QMetaObject::invokeMethod(apps, "activated", Q_ARG(int, 1));
        QTRY_COMPARE(apps->property("currentText").toString(), QStringLiteral("Onshape"));
        QTRY_VERIFY(byName("useSuggestedButton")->property("visible").toBool());
        // the seeding already put the suggestions in; the user changes one, then asks for the suggestions again
        QTRY_VERIFY(!rig->bridge->buttonBindings().isEmpty());
        rig->bridge->setButton(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0, CommandRef{QStringLiteral("Part Studio"), QStringLiteral("extrude")});
        QMetaObject::invokeMethod(byName("useSuggestedButton"), "clicked");
        QTRY_COMPARE(rig->bridge->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0)->baseId, QStringLiteral("newSketch"));
    }

    void bridgeTabShowsBindingsMadeElsewhere()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        teachTheBridgeOnshapesCommands(*rig);
        QTRY_VERIFY(commandCombo(0) && commandCombo(0)->property("count").toInt() == 4);
        rig->bridge->setButton(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0, CommandRef{QStringLiteral("Part Studio"), QStringLiteral("extrude")});
        QTRY_COMPARE(commandCombo(0)->property("currentIndex").toInt(), 1);
    }

    QString entryText(QQuickItem *combo, int i)
    {
        QString text;
        QMetaObject::invokeMethod(combo, "textAt", Q_RETURN_ARG(QString, text), Q_ARG(int, i));
        return text;
    }

    void bridgeTabListsTheContextsOwnCommandsFirstAndPlain()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        teachTheBridgeOnshapesCommands(*rig);
        QTRY_VERIFY(commandCombo(0) && commandCombo(0)->property("count").toInt() == 4);
        // context Part Studio: its commands without a prefix, then the others with their category
        QCOMPARE(entryText(commandCombo(0), 1), QStringLiteral("Extrude"));
        QCOMPARE(entryText(commandCombo(0), 2), QStringLiteral("Fillet"));
        QCOMPARE(entryText(commandCombo(0), 3), QStringLiteral("Sketch: Line"));
        // switch to Sketch: now Line is first and plain, the Part Studio ones are prefixed
        auto *sets = byName("buttonSetCombo");
        QVERIFY(sets->setProperty("currentIndex", 0));
        QMetaObject::invokeMethod(sets, "activated", Q_ARG(int, 0));
        QTRY_COMPARE(entryText(commandCombo(0), 1), QStringLiteral("Line"));
        QCOMPARE(entryText(commandCombo(0), 2), QStringLiteral("Part Studio: Extrude"));
        QCOMPARE(entryText(commandCombo(0), 3), QStringLiteral("Part Studio: Fillet"));
    }

    void bridgeTabCanRestoreTheDefaults()
    {
        NEED_BUS();
        auto rig = startBridgeDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->bridgeAvailable());
        selectBridgeTab();
        rig->bridge->setAllowedOrigins({QStringLiteral("https://x.example")});
        rig->bridge->setAllowedClients({QStringLiteral("X")});
        QTRY_COMPARE(byName("originsEditor")->property("count").toInt(), 1);
        QMetaObject::invokeMethod(byName("restoreAllowedButton"), "clicked");
        QTRY_COMPARE(rig->bridge->allowedOrigins(), BridgeService::defaultOrigins());
        QCOMPARE(rig->bridge->allowedClients(), BridgeService::defaultClients());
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
        QVERIFY(tabs->setProperty("currentIndex", 6));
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

    void deviceTabShowsModelUsbIdAndHidVersionWhenKnown()
    {
        QTemporaryDir sys;
        QVERIFY(QDir().mkpath(sys.filePath(QStringLiteral("event31/device/id"))));
        QFile v(sys.filePath(QStringLiteral("event31/device/id/version")));
        QVERIFY(v.open(QIODevice::WriteOnly));
        v.write("0111\n");
        v.close();
        server.setStringReply(DevPath, "/dev/input/event31");
        server.config.usbVendor = 0x256f;
        server.config.usbProduct = 0xc63a;
        core->setSysInputRoot(sys.path());
        core->reconnect();
        selectDeviceTab();
        QTRY_COMPARE(byName("deviceUsbIdLabel")->property("text").toString(), QStringLiteral("256f:c63a"));
        QCOMPARE(byName("deviceModelLabel")->property("text").toString(), QStringLiteral("3Dconnexion SpaceMouse Wireless Bluetooth Edition"));
        QCOMPARE(byName("deviceHidVersionLabel")->property("text").toString(), QStringLiteral("0111"));
        QVERIFY(byName("deviceModelLabel")->property("visible").toBool());
        QVERIFY(byName("deviceUsbIdLabel")->property("visible").toBool());
        QVERIFY(byName("deviceHidVersionLabel")->property("visible").toBool());
    }

    void deviceTabHidesTheRowsItCannotFill()
    {
        QTemporaryDir sys; // no usb id from the daemon, nothing in sysfs
        server.setStringReply(DevPath, "/dev/input/event31");
        core->setSysInputRoot(sys.path());
        core->reconnect();
        selectDeviceTab();
        QTRY_COMPARE(byName("devicePathLabel")->property("text").toString(), QStringLiteral("/dev/input/event31"));
        QVERIFY(!byName("deviceModelLabel")->property("visible").toBool());
        QVERIFY(!byName("deviceUsbIdLabel")->property("visible").toBool());
        QVERIFY(!byName("deviceHidVersionLabel")->property("visible").toBool());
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

    /// Instantiates ui/ViewNavigator.qml, the pure maths behind the 3D tab (no Quick3D needed).
    QObject *makeNavigator()
    {
        QQmlComponent comp(view->engine(), QUrl::fromLocalFile(QString::fromLatin1(KCM_QML_DIR) + QStringLiteral("/ViewNavigator.qml")));
        QObject *nav = comp.create();
        if (!nav) qWarning() << comp.errors();
        return nav;
    }
    static QVariantList motion(double a, double b, double c, double d, double e, double f)
    { return {a, b, c, d, e, f}; }

    void navigatorTranslatesWithThePuck()
    {
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        nav->setProperty("motion", motion(1, 0.5, -1, 0, 0, 0)); // right, up, and the puck PULLED (z < 0)
        const double speed = nav->property("moveSpeed").toDouble();
        QMetaObject::invokeMethod(nav.get(), "step", Q_ARG(QVariant, 0.1));
        const auto p = nav->property("position").value<QVector3D>();
        QCOMPARE(p.x(), float(speed * 0.1));
        QCOMPARE(p.y(), float(speed * 0.05));
        QCOMPARE(p.z(), float(speed * nav->property("depthSpeedFactor").toDouble() * 0.1)); // pulled: closer, and depth moves faster
    }

    void navigatorRotatesAndResets()
    {
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        nav->setProperty("motion", motion(0, 0, 0, 0, 1, 0)); // full twist
        nav->setProperty("turnSpeed", 90.0);
        for (int i = 0; i < 10; ++i) QMetaObject::invokeMethod(nav.get(), "step", Q_ARG(QVariant, 0.1)); // 90 degrees about Y
        const auto q = nav->property("rotation").value<QQuaternion>();
        QCOMPARE(q.toEulerAngles().y(), 90.0f);
        QVERIFY(qAbs(q.length() - 1.0f) < 1e-4f); // stays a unit quaternion
        QMetaObject::invokeMethod(nav.get(), "reset");
        QCOMPARE(nav->property("position").value<QVector3D>(), QVector3D());
        QCOMPARE(nav->property("rotation").value<QQuaternion>(), QQuaternion());
    }

    void navigatorComposesRotationsInViewSpace()
    {
        // Roll 90 degrees about Z, tilt about X, then twist about Y. Every later turn is about the
        // view's axis, applied on the left of the earlier ones; chaining all three exercises every
        // cross term of the quaternion product.
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        nav->setProperty("turnSpeed", 90.0);
        const QVariantList phases[] = {motion(0, 0, 0, 0, 0, 1), motion(0, 0, 0, 1, 0, 0), motion(0, 0, 0, 0, 1, 0)};
        for (const auto &m : phases) {
            nav->setProperty("motion", m);
            for (int i = 0; i < 10; ++i) QMetaObject::invokeMethod(nav.get(), "step", Q_ARG(QVariant, 0.1));
        }
        const auto q = nav->property("rotation").value<QQuaternion>();
        const QQuaternion expected = QQuaternion::fromAxisAndAngle(0, 1, 0, 90) * QQuaternion::fromAxisAndAngle(1, 0, 0, 90)
                                   * QQuaternion::fromAxisAndAngle(0, 0, 1, 90);
        for (const QVector3D probe : {QVector3D(0.3f, 0.5f, 0.7f), QVector3D(1, 0, 0), QVector3D(0, 1, 0)}) {
            const QVector3D a = q.rotatedVector(probe), b = expected.rotatedVector(probe); // q and -q are the same rotation
            QVERIFY2((a - b).length() < 1e-3f, qPrintable(QStringLiteral("%1,%2,%3 vs %4,%5,%6").arg(a.x()).arg(a.y()).arg(a.z()).arg(b.x()).arg(b.y()).arg(b.z())));
        }
    }

    // ---- the test view looks like a CAD program's default view (Onshape: Z up, isometric) ----
    static QVector3D vec(const QVariant &v) { return v.value<QVector3D>(); }
    QVector3D cadAxis(QObject *nav, const char *name)
    {
        QVariant r;
        QMetaObject::invokeMethod(nav, "cadAxis", Q_RETURN_ARG(QVariant, r), Q_ARG(QVariant, QString::fromLatin1(name)));
        return vec(r);
    }
    /// Where a world direction points on screen: (right, up), from the camera's position alone.
    QPointF onScreen(QObject *nav, const QVector3D &dir)
    {
        const QVector3D pos = nav->property("cameraPosition").value<QVector3D>();
        const QVector3D forward = (-pos).normalized();
        const QVector3D right = QVector3D::crossProduct(forward, QVector3D(0, 1, 0)).normalized();
        const QVector3D up = QVector3D::crossProduct(right, forward);
        return {QVector3D::dotProduct(dir, right), QVector3D::dotProduct(dir, up)};
    }

    void cadAxesAreRightHandedWithZUp()
    {
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        const QVector3D x = cadAxis(nav.get(), "X"), y = cadAxis(nav.get(), "Y"), z = cadAxis(nav.get(), "Z");
        QVERIFY((QVector3D::crossProduct(x, y) - z).length() < 1e-5f); // X cross Y = Z
        QCOMPARE(z, QVector3D(0, 1, 0));                                // Z is up in the scene
        QVERIFY(qAbs(x.length() - 1) < 1e-5f && qAbs(y.length() - 1) < 1e-5f);
    }

    void theDefaultViewIsIsometricLikeOnshapes()
    {
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        const QVector3D pos = nav->property("cameraPosition").value<QVector3D>();
        const double elevation = qRadiansToDegrees(qAtan2(pos.y(), qSqrt(pos.x() * pos.x() + pos.z() * pos.z())));
        QVERIFY2(qAbs(elevation - 35.26) < 0.5, qPrintable(QString::number(elevation))); // isometric elevation
        QVERIFY2(qAbs(qAbs(pos.x()) - pos.z()) < 1e-4f, "equal angles to the two horizontal axes");

        // X comes towards you and to the lower right, Y goes away to the upper right, Z straight up.
        const QPointF sx = onScreen(nav.get(), cadAxis(nav.get(), "X")), sy = onScreen(nav.get(), cadAxis(nav.get(), "Y")),
                      sz = onScreen(nav.get(), cadAxis(nav.get(), "Z"));
        QVERIFY2(sx.x() > 0.3 && sx.y() < -0.1, qPrintable(QStringLiteral("X on screen: %1, %2").arg(sx.x()).arg(sx.y())));
        QVERIFY2(sy.x() > 0.3 && sy.y() > 0.1, qPrintable(QStringLiteral("Y on screen: %1, %2").arg(sy.x()).arg(sy.y())));
        QVERIFY2(qAbs(sz.x()) < 1e-3 && sz.y() > 0.5, qPrintable(QStringLiteral("Z on screen: %1, %2").arg(sz.x()).arg(sz.y())));
    }

    void standardViewsShowTheAxesTheWayACadProgramDoes_data()
    {
        QTest::addColumn<QString>("view");
        QTest::addColumn<QPointF>("x"); // where CAD's X, Y, Z point on screen (right, up); unit length or ~0 when end-on
        QTest::addColumn<QPointF>("y");
        QTest::addColumn<QPointF>("z");
        QTest::newRow("front") << "front" << QPointF(1, 0) << QPointF(0, 0) << QPointF(0, 1);
        QTest::newRow("back") << "back" << QPointF(-1, 0) << QPointF(0, 0) << QPointF(0, 1);
        QTest::newRow("right") << "right" << QPointF(0, 0) << QPointF(1, 0) << QPointF(0, 1);
        QTest::newRow("left") << "left" << QPointF(0, 0) << QPointF(-1, 0) << QPointF(0, 1);
        QTest::newRow("top") << "top" << QPointF(1, 0) << QPointF(0, 1) << QPointF(0, 0);
        QTest::newRow("bottom") << "bottom" << QPointF(1, 0) << QPointF(0, -1) << QPointF(0, 0);
    }
    void standardViewsShowTheAxesTheWayACadProgramDoes()
    {
        QFETCH(QString, view);
        QFETCH(QPointF, x);
        QFETCH(QPointF, y);
        QFETCH(QPointF, z);
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        nav->setProperty("cameraView", view);
        const QVector3D pos = nav->property("cameraPosition").value<QVector3D>();
        QVERIFY2(qAbs(pos.length() - 7.794f) < 0.01f, "every view is the same distance away");
        const QPair<const char *, QPointF> want[] = {{"X", x}, {"Y", y}, {"Z", z}};
        for (const auto &w : want) {
            const QPointF got = onScreen(nav.get(), cadAxis(nav.get(), w.first));
            QVERIFY2(qAbs(got.x() - w.second.x()) < 0.01 && qAbs(got.y() - w.second.y()) < 0.01,
                     qPrintable(QStringLiteral("%1 in the %2 view: %3, %4").arg(QLatin1String(w.first), view).arg(got.x()).arg(got.y())));
        }
    }

    void theSceneCameraLooksAtTheObjectInEveryView()
    {
        // After a change of view the camera must point at the origin from its new position (it once kept
        // the old direction, so the object slid out of sight).
        select3dTab();
        auto *loader = byName("sceneLoader");
        QTRY_VERIFY(loader->property("status").toInt() != 2);
        if (loader->property("status").toInt() != 1) QSKIP("Qt Quick 3D is not usable in this environment");
        auto *scene = loader->property("item").value<QObject *>();
        auto *nav = view->rootObject()->findChild<QObject *>(QStringLiteral("viewNavigator"));
        auto *camera = scene->findChild<QObject *>(QStringLiteral("sceneCamera"));
        QVERIFY(nav && camera);
        for (const char *name : {"front", "back", "left", "right", "top", "bottom", "isometric"}) {
            nav->setProperty("cameraView", QString::fromLatin1(name));
            QTRY_VERIFY2(qAbs(camera->property("position").value<QVector3D>().distanceToPoint(
                                  nav->property("cameraPosition").value<QVector3D>())) < 1e-3f, name);
            const QVector3D pos = camera->property("position").value<QVector3D>();
            const QVector3D forward = camera->property("rotation").value<QQuaternion>().rotatedVector(QVector3D(0, 0, -1));
            const QVector3D wanted = (-pos).normalized();
            QVERIFY2(QVector3D::dotProduct(forward, wanted) > 0.999f,
                     qPrintable(QStringLiteral("%1: looks %2,%3,%4").arg(QLatin1String(name)).arg(forward.x()).arg(forward.y()).arg(forward.z())));
        }
    }

    void theCameraSelectorChangesTheViewAndPutsTheObjectBack()
    {
        select3dTab();
        auto *combo = byName("cameraCombo");
        QVERIFY(combo);
        QCOMPARE(combo->property("currentIndex").toInt(), 0); // isometric by default
        auto *nav = view->rootObject()->findChild<QObject *>(QStringLiteral("viewNavigator")); // a QtObject, not an Item
        QVERIFY(nav);
        nav->setProperty("position", QVector3D(1, 1, 1));
        QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 1)); // Front
        QCOMPARE(nav->property("cameraView").toString(), QStringLiteral("front"));
        QCOMPARE(nav->property("position").value<QVector3D>(), QVector3D());
        QCOMPARE(combo->property("currentIndex").toInt(), 1);
    }

    void theFloorIsBelowEverywhereTheObjectCanGoWhicheverWayTheCameraLooks()
    {
        // A ground plane, as in a slicer. The object (arrows included) reaches objectRadius from its centre and its
        // centre can be anywhere in the camera's box (+-limit across, depthNear..depthFar deep); the floor must lie
        // below the lowest point of all that, or it would cut through the object.
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        const double limit = nav->property("limit").toDouble(), far = nav->property("depthFar").toDouble();
        const double near = nav->property("depthNear").toDouble(), radius = nav->property("objectRadius").toDouble();
        QVERIFY(far >= 10.0); // pushing away has real range
        for (const QQuaternion &view : {QQuaternion(), QQuaternion::fromEulerAngles(-30, 25, 0), QQuaternion::fromEulerAngles(-55, -40, 10),
                                         QQuaternion::fromEulerAngles(20, 0, 0)}) {
            nav->setProperty("viewRotation", view);
            const double floorY = nav->property("floorY").toDouble();
            double lowest = 1e9;
            for (float x : {float(-limit), float(limit)})
                for (float y : {float(-limit), float(limit)})
                    for (float z : {float(-far), float(near)})
                        lowest = qMin(lowest, double(view.rotatedVector(QVector3D(x, y, z)).y()) - radius);
            QVERIFY2(floorY < lowest, qPrintable(QStringLiteral("floor %1 vs lowest reach %2 (view %3)").arg(floorY).arg(lowest).arg(view.toEulerAngles().x())));
        }
    }

    void theFloorFollowsTheCameraSoItIsNotTooFarDownWhenLookingLevel()
    {
        // Not a loose guess: looking level the lowest reach is much higher than when looking steeply down.
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        nav->setProperty("viewRotation", QQuaternion());
        const double level = nav->property("floorY").toDouble();
        nav->setProperty("viewRotation", QQuaternion::fromEulerAngles(-55, 0, 0));
        const double steep = nav->property("floorY").toDouble();
        QVERIFY2(steep < level - 3.0, qPrintable(QStringLiteral("level %1 steep %2").arg(level).arg(steep)));
    }

    // ---- motion follows the view: push/pull is depth, left/right and up/down are the screen's ----
    static QQuaternion yaw(float degrees) { return QQuaternion::fromAxisAndAngle(0, 1, 0, degrees); }

    void pushAndPullMoveAlongTheViewAxisWhateverWayTheCameraLooks()
    {
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        nav->setProperty("viewRotation", yaw(90)); // the camera is turned a quarter: its +z (towards the viewer) is world +x
        const double speed = nav->property("moveSpeed").toDouble() * nav->property("depthSpeedFactor").toDouble();
        nav->setProperty("motion", motion(0, 0, -1, 0, 0, 0)); // the puck pulled towards you: the object comes closer
        QMetaObject::invokeMethod(nav.get(), "step", Q_ARG(QVariant, 0.1));
        const auto p = nav->property("position").value<QVector3D>();
        QVERIFY2(qAbs(p.x() - float(speed * 0.1)) < 1e-4f, qPrintable(QString::number(p.x())));
        QVERIFY(qAbs(p.y()) < 1e-4f && qAbs(p.z()) < 1e-4f);
    }

    void sidewaysAndUpwardsMotionAreTheScreensToo()
    {
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        nav->setProperty("viewRotation", yaw(90)); // camera right = world -z
        nav->setProperty("motion", motion(1, 0, 0, 0, 0, 0));
        const double speed = nav->property("moveSpeed").toDouble();
        QMetaObject::invokeMethod(nav.get(), "step", Q_ARG(QVariant, 0.1));
        auto p = nav->property("position").value<QVector3D>();
        QVERIFY2(qAbs(p.z() + float(speed * 0.1)) < 1e-4f && qAbs(p.x()) < 1e-4f, qPrintable(QString::number(p.z())));
        nav->setProperty("viewRotation", QQuaternion::fromAxisAndAngle(1, 0, 0, -90)); // looking straight down: camera up = world -z
        QMetaObject::invokeMethod(nav.get(), "reset");
        nav->setProperty("motion", motion(0, 1, 0, 0, 0, 0));
        QMetaObject::invokeMethod(nav.get(), "step", Q_ARG(QVariant, 0.1));
        p = nav->property("position").value<QVector3D>();
        QVERIFY2(qAbs(p.z() + float(speed * 0.1)) < 1e-4f && qAbs(p.y()) < 1e-4f, qPrintable(QString::number(p.z())));
    }

    void rotationAxesFollowTheViewToo()
    {
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        nav->setProperty("viewRotation", yaw(90)); // camera x axis = world -z
        nav->setProperty("turnSpeed", 90.0);
        nav->setProperty("motion", motion(0, 0, 0, 1, 0, 0)); // tilt forward/back: about the camera's x axis
        for (int i = 0; i < 10; ++i) QMetaObject::invokeMethod(nav.get(), "step", Q_ARG(QVariant, 0.1));
        const auto q = nav->property("rotation").value<QQuaternion>();
        const QQuaternion expected = QQuaternion::fromAxisAndAngle(0, 0, -1, 90); // 90 degrees about world -z
        for (const QVector3D probe : {QVector3D(1, 0, 0), QVector3D(0, 1, 0), QVector3D(0.3f, 0.5f, 0.7f)})
            QVERIFY((q.rotatedVector(probe) - expected.rotatedVector(probe)).length() < 1e-3f);
    }

    void pushingThePuckSendsTheObjectAwayAndPullingBringsItCloser()
    {
        std::unique_ptr<QObject> nav(makeNavigator()); // identity view: closer = world +z
        QVERIFY(nav);
        nav->setProperty("motion", motion(0, 0, 1, 0, 0, 0)); // push
        QMetaObject::invokeMethod(nav.get(), "step", Q_ARG(QVariant, 0.1));
        QVERIFY(nav->property("position").value<QVector3D>().z() < 0);
        QMetaObject::invokeMethod(nav.get(), "reset");
        nav->setProperty("motion", motion(0, 0, -1, 0, 0, 0)); // pull
        QMetaObject::invokeMethod(nav.get(), "step", Q_ARG(QVariant, 0.1));
        QVERIFY(nav->property("position").value<QVector3D>().z() > 0);
    }

    void thePositionReadoutIsInTheCamerasTerms()
    {
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        nav->setProperty("viewRotation", yaw(90)); // world +x is the camera's towards-the-viewer axis
        nav->setProperty("position", QVector3D(2, 0, 0));
        const auto v = nav->property("viewPosition").value<QVector3D>();
        QVERIFY2(qAbs(v.z() - 2.0f) < 1e-4f && qAbs(v.x()) < 1e-4f && qAbs(v.y()) < 1e-4f,
                 qPrintable(QStringLiteral("%1,%2,%3").arg(v.x()).arg(v.y()).arg(v.z())));
    }

    void depthHasALongRangeAndStopsAtTheEnds()
    {
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        const double far = nav->property("depthFar").toDouble(), near = nav->property("depthNear").toDouble();
        nav->setProperty("motion", motion(0, 0, 1, 0, 0, 0)); // the puck pushed away for a long time
        for (int i = 0; i < 600; ++i) QMetaObject::invokeMethod(nav.get(), "step", Q_ARG(QVariant, 0.1));
        QCOMPARE(nav->property("position").value<QVector3D>().z(), float(-far));
        nav->setProperty("motion", motion(0, 0, -1, 0, 0, 0)); // and pulled back
        for (int i = 0; i < 600; ++i) QMetaObject::invokeMethod(nav.get(), "step", Q_ARG(QVariant, 0.1));
        QCOMPARE(nav->property("position").value<QVector3D>().z(), float(near));
        QVERIFY(far > near * 3); // far more room to go away than to come close: the camera is in the way
    }

    void limitsAreAppliedInViewSpaceNotWorldSpace()
    {
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        nav->setProperty("viewRotation", yaw(90));
        const double far = nav->property("depthFar").toDouble();
        nav->setProperty("motion", motion(0, 0, 1, 0, 0, 0)); // pushed away from the camera = world -x here
        for (int i = 0; i < 600; ++i) QMetaObject::invokeMethod(nav.get(), "step", Q_ARG(QVariant, 0.1));
        const auto p = nav->property("position").value<QVector3D>();
        QVERIFY2(qAbs(p.x() + float(far)) < 1e-3f, qPrintable(QString::number(p.x())));
        QVERIFY(qAbs(p.z()) < 1e-3f);
    }

    void navigatorIgnoresStallsAndStaysInView()
    {
        std::unique_ptr<QObject> nav(makeNavigator());
        QVERIFY(nav);
        nav->setProperty("motion", motion(1, 0, 0, 0, 0, 0));
        const double speed = nav->property("moveSpeed").toDouble();
        QMetaObject::invokeMethod(nav.get(), "step", Q_ARG(QVariant, 5.0)); // the UI hung for 5 s
        QVERIFY(nav->property("position").value<QVector3D>().x() <= float(speed * 0.1) + 1e-4f);
        for (int i = 0; i < 1000; ++i) QMetaObject::invokeMethod(nav.get(), "step", Q_ARG(QVariant, 0.1));
        QCOMPARE(nav->property("position").value<QVector3D>().x(), float(nav->property("limit").toDouble()));
    }

    void select3dTab()
    {
        auto *tabs = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs"));
        QVERIFY(tabs->setProperty("currentIndex", 2));
        QTest::qWait(100);
    }

    void the3dTabFliesTheObjectWithThePuckAndResets()
    {
        auto *nav = view->rootObject()->findChild<QObject *>(QStringLiteral("viewNavigator"));
        QVERIFY(nav);
        QCOMPARE(nav->property("position").value<QVector3D>(), QVector3D());
        select3dTab();
        server.sendMotion(350, 0, 0, 0, 0, 0);
        QTRY_VERIFY(nav->property("position").value<QVector3D>().x() > 0.05f);
        server.sendMotion(0, 0, 0, 0, 0, 0);
        QTRY_COMPARE(model->motion().value(0).toDouble(), 0.0); // the puck really is at rest before we reset
        clickCentre(byName("resetViewButton"));
        QTRY_COMPARE(nav->property("position").value<QVector3D>(), QVector3D());
    }

    void navigatorStandsStillWhileTheTabIsHidden()
    {
        auto *nav = view->rootObject()->findChild<QObject *>(QStringLiteral("viewNavigator"));
        server.sendMotion(350, 0, 0, 0, 0, 0);
        QTRY_COMPARE(model->motion().value(0).toDouble(), 1.0);
        QTest::qWait(200); // Test tab is showing, not 3D
        QCOMPARE(nav->property("position").value<QVector3D>(), QVector3D());
    }

    void sceneEitherLoadsOrShowsTheFallbackMessage()
    {
        select3dTab();
        auto *loader = byName("sceneLoader");
        auto *fallback = byName("scene3dFallback");
        QVERIFY(loader && fallback);
        QTRY_VERIFY(loader->property("status").toInt() != 2 /* Loading */);
        const bool failed = loader->property("status").toInt() == 3; // Loader.Error
        QCOMPARE(fallback->property("visible").toBool(), failed);
        QVERIFY(failed || loader->property("item").value<QObject *>() != nullptr);
    }

    void loadedSceneHasGridAxisNamesAndTheDeviceHasItsMarkerDot()
    {
        select3dTab();
        auto *loader = byName("sceneLoader");
        QTRY_VERIFY(loader->property("status").toInt() != 2);
        if (loader->property("status").toInt() != 1 /* Ready */) QSKIP("Qt Quick 3D is not usable in this environment");
        auto *scene = loader->property("item").value<QObject *>();
        QVERIFY(scene);
        QVERIFY(scene->findChild<QObject *>(QStringLiteral("floorGrid")));
        for (const char *n : {"axisLabelX", "axisLabelY", "axisLabelZ"})
            QVERIFY2(scene->findChild<QObject *>(QString::fromLatin1(n)), n);
        QCOMPARE(scene->findChild<QObject *>(QStringLiteral("axisLabelY"))->property("text").toString(), QStringLiteral("Y"));
        // the small device on this tab carries the white dot on its puck
        QTRY_VERIFY(view->rootObject()->findChild<QObject *>(QStringLiteral("puckDot")));
        for (const char *n : {"puckDome", "logoDecal", "statusLed"}) // details copied from the real device
            QVERIFY2(view->rootObject()->findChild<QObject *>(QString::fromLatin1(n)), n);
    }

    void the3dViewFillsTheSpaceTheWindowOffers()
    {
        select3dTab();
        auto *loader = byName("sceneLoader");
        QTRY_VERIFY(loader->property("status").toInt() != 2);
        QTRY_VERIFY2(loader->height() >= view->height() - 300, qPrintable(QStringLiteral("view is %1 px high in a %2 px window").arg(loader->height()).arg(view->height())));
        view->resize(900, 1000); // a taller window gives the view more room
        QTRY_VERIFY(loader->height() >= 1000 - 300);
    }

    void axisNamesAreClippedToTheView()
    {
        select3dTab();
        auto *loader = byName("sceneLoader");
        QTRY_VERIFY(loader->property("status").toInt() != 2);
        if (loader->property("status").toInt() != 1) QSKIP("Qt Quick 3D is not usable in this environment");
        QVERIFY(loader->property("item").value<QObject *>()->property("clip").toBool());
    }

    void puckIsAnHourglassAndTheBaseIsAFlaredSkirt()
    {
        QQmlComponent comp(view->engine(), QUrl::fromLocalFile(QString::fromLatin1(KCM_QML_DIR) + QStringLiteral("/DeviceShape.qml")));
        std::unique_ptr<QObject> shape(comp.create());
        QVERIFY2(shape, qPrintable(comp.errorString()));
        auto radius = [&](const char *fn, double t) {
            QVariant r;
            QMetaObject::invokeMethod(shape.get(), fn, Q_RETURN_ARG(QVariant, r), Q_ARG(QVariant, t));
            return r.toDouble();
        };
        const double foot = radius("puckRadius", 0), waist = radius("puckRadius", 0.55), top = radius("puckRadius", 1);
        QVERIFY(waist < foot - 0.15); // pinched compared with the foot...
        QVERIFY(waist < top - 0.1);   // ...and with the flare at the top
        QVERIFY(top < foot);          // the top flares less than the foot
        for (double t = 0; t < 0.5; t += 0.05) // narrowing monotonically down to the waist
            QVERIFY(radius("puckRadius", t) >= radius("puckRadius", t + 0.05) - 1e-9);
        for (double t = 0.6; t < 0.95; t += 0.05) // and widening again above it
            QVERIFY(radius("puckRadius", t + 0.05) >= radius("puckRadius", t) - 1e-9);
        const double lower = radius("puckRadius", 0.25), upper = radius("puckRadius", 0.8);
        QVERIFY(lower < foot - 0.05 && lower > waist + 0.05); // strictly in between, i.e. curved, not a straight tube
        QVERIFY(upper < top && upper > waist + 0.02);
        QVERIFY(radius("baseRadius", 0) > radius("baseRadius", 1) + 0.1); // steel band bulges out towards the table
        QVERIFY(radius("baseRadius", 0.2) > radius("baseRadius", 0.9)); // and eases in under the collar
        QVERIFY(radius("collarRadius", 0) > radius("collarRadius", 1) + 0.1); // the black collar tapers upwards
        // proportions of the real device: a low steel band (~25% of the height), the collar (~25%) and the puck (~50%)
        QVERIFY(radius("stackHeight", 0) > 0); // steel
        const double steel = radius("stackHeight", 0), collar = radius("stackHeight", 1), puckH = radius("stackHeight", 2);
        const double total = steel + collar + puckH;
        QVERIFY(steel / total > 0.20 && steel / total < 0.32);
        QVERIFY(collar / total > 0.20 && collar / total < 0.30);
        QVERIFY(puckH / total > 0.42 && puckH / total < 0.56);
        // the glossy top is a convex dome: highest in the middle, falling away to the rim
        const double mid = radius("domeHeightAt", 0), shoulder = radius("domeHeightAt", 0.9), rim = radius("domeHeightAt", 1.3);
        QVERIFY(mid > 0.1);
        QVERIFY(mid > shoulder + 0.03 && shoulder > rim + 0.03);
        QVERIFY(qAbs(rim) < 1e-9);
        QCOMPARE(radius("puckRadius", -3), foot); // out-of-range input is clamped
        QCOMPARE(radius("puckRadius", 9), top);
    }

    void deviceModelFitsItsWidthWhateverTheViewShape()
    {
        // The small device on the 3D tab is tall and narrow. A vertical field of view would crop it at
        // the sides, so it must be fitted to the width.
        select3dTab();
        auto *loader = byName("sceneLoader");
        QTRY_VERIFY(loader->property("status").toInt() != 2);
        if (loader->property("status").toInt() != 1) QSKIP("Qt Quick 3D is not usable in this environment");
        auto *cam = view->rootObject()->findChild<QObject *>(QStringLiteral("deviceCamera"));
        QTRY_VERIFY(cam = view->rootObject()->findChild<QObject *>(QStringLiteral("deviceCamera")));
        QCOMPARE(cam->property("fieldOfViewOrientation").toInt(), 1); // PerspectiveCamera.Horizontal
    }

    void moduleIsCalled3DMouseInEveryLanguage()
    {
        QFile f(QStringLiteral(KCM_QML_DIR) + QStringLiteral("/../kcm_kspacemouse.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const auto plugin = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("KPlugin")).toObject();
        QCOMPARE(plugin.value(QStringLiteral("Name")).toString(), QStringLiteral("3D Mouse"));
        for (const QString &key : plugin.keys())
            QVERIFY2(!key.startsWith(QLatin1String("Name[")), qPrintable(key + QStringLiteral(" renames the module")));
    }

    void selectProfilesTab()
    {
        auto *tabs = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs"));
        QVERIFY(tabs->setProperty("currentIndex", 5));
        QTest::qWait(100);
    }
    /// The page scrolls in the real window and the offscreen screen is small, so controls far down the page
    /// are toggled the way the user would: the checkbox flips and announces it.
    void toggleCheck(QQuickItem *box)
    {
        QVERIFY(box);
        QVERIFY(box->setProperty("checked", !box->property("checked").toBool()));
        QMetaObject::invokeMethod(box, "toggled");
    }
    QQuickItem *profileRow(int i)
    {
        QQuickItem *row = nullptr;
        QMetaObject::invokeMethod(byName("profileList"), "itemAtIndex", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, i));
        return row;
    }

    void profilesTabListsTheProfilesAndSelectsOneOnClick()
    {
        selectProfilesTab();
        auto *list = byName("profileList");
        QVERIFY(list);
        QTRY_COMPARE(list->property("count").toInt(), 2);
        QCOMPARE(profilesModel->current(), 0);
        QTRY_VERIFY(profileRow(1));
        clickCentre(profileRow(1));
        QTRY_COMPARE(profilesModel->current(), 1);
        QCOMPARE(byName("nameField")->property("text").toString(), QStringLiteral("FreeCAD"));
    }

    void profilesTabButtonsAddDuplicateMoveAndRemove()
    {
        selectProfilesTab();
        clickCentre(byName("addProfileButton"));
        QTRY_COMPARE(profilesModel->rowCount(), 3);
        QCOMPARE(profilesModel->current(), 2);
        clickCentre(byName("duplicateProfileButton"));
        QTRY_COMPARE(profilesModel->rowCount(), 4);
        QCOMPARE(profilesModel->current(), 3);
        const QString moved = profilesModel->currentId();
        clickCentre(byName("moveUpButton"));
        QTRY_COMPARE(profilesModel->current(), 2);
        QCOMPARE(profilesModel->currentId(), moved);
        clickCentre(byName("removeProfileButton"));
        QTRY_COMPARE(profilesModel->rowCount(), 3);
        QVERIFY(profilesModel->isDirty());
    }

    void profilesTabEditsNameAppsAndPattern()
    {
        selectProfilesTab();
        auto *name = byName("nameField");
        QVERIFY(name->setProperty("text", QStringLiteral("My Blender")));
        QMetaObject::invokeMethod(name, "textEdited");
        QTRY_COMPARE(profilesModel->currentName(), QStringLiteral("My Blender"));
        auto *appField = byName("appIdField");
        QVERIFY(appField->setProperty("text", QStringLiteral("org.other.App")));
        QTRY_VERIFY(byName("addAppIdButton")->property("enabled").toBool());
        clickCentre(byName("addAppIdButton"));
        QTRY_COMPARE(profilesModel->currentAppIds().size(), 2);
        QCOMPARE(appField->property("text").toString(), QString()); // cleared for the next one
        auto *pattern = byName("titlePatternField");
        QVERIFY(pattern->setProperty("text", QStringLiteral("(oops")));
        QMetaObject::invokeMethod(pattern, "textEdited");
        QTRY_VERIFY(byName("titlePatternError")->property("visible").toBool());
        QVERIFY(pattern->setProperty("text", QStringLiteral("^ok")));
        QMetaObject::invokeMethod(pattern, "textEdited");
        QTRY_VERIFY(!byName("titlePatternError")->property("visible").toBool());
    }

    void profilesTabWebResponseBoxesReachTheModelAndLockTheirSliders()
    {
        selectProfilesTab();
        profilesModel->setCurrent(1);
        QTRY_VERIFY(!byName("overrideBridgeCurveCheck")->property("checked").toBool());
        QVERIFY(!byName("profileCurveSlider")->property("enabled").toBool());
        QVERIFY(!byName("profileDeadZoneSlider")->property("enabled").toBool());
        toggleCheck(byName("overrideBridgeCurveCheck"));
        QTRY_VERIFY(profilesModel->overrideBridgeCurve());
        QTRY_VERIFY(byName("profileCurveSlider")->property("enabled").toBool());
        auto *sl = byName("profileCurveSlider");
        QVERIFY(sl->setProperty("value", 1.7));
        QMetaObject::invokeMethod(sl, "moved");
        QTRY_COMPARE(profilesModel->bridgeCurve(), 1.7);
        toggleCheck(byName("overrideBridgeDeadZoneCheck"));
        QTRY_VERIFY(profilesModel->overrideBridgeDeadZone());
        auto *dz = byName("profileDeadZoneSlider");
        QVERIFY(dz->setProperty("value", 12.0));
        QMetaObject::invokeMethod(dz, "moved");
        QTRY_COMPARE(profilesModel->bridgeDeadZone(), 12.0);
    }

    void profilesTabOverrideBoxesReachTheModelAndLockTheirControls()
    {
        selectProfilesTab();
        profilesModel->setCurrent(1); // FreeCAD overrides nothing
        QTRY_VERIFY(!byName("overrideSensitivityCheck")->property("checked").toBool());
        QVERIFY(!byName("sensitivitySpin")->property("enabled").toBool());
        toggleCheck(byName("overrideSensitivityCheck"));
        QTRY_VERIFY(profilesModel->overrideSensitivity());
        QTRY_VERIFY(byName("sensitivitySpin")->property("enabled").toBool());
        toggleCheck(byName("overrideInvertCheck"));
        QTRY_VERIFY(profilesModel->overrideInvert());
        QQuickItem *inv1 = nullptr;
        QMetaObject::invokeMethod(byName("invertChecks"), "itemAt", Q_RETURN_ARG(QQuickItem *, inv1), Q_ARG(int, 1));
        toggleCheck(inv1);
        QTRY_VERIFY(profilesModel->inverted().value(1).toBool());
        toggleCheck(byName("overrideSwapCheck"));
        QTRY_VERIFY(profilesModel->overrideSwapYZ());
        toggleCheck(byName("swapCheck"));
        QTRY_VERIFY(profilesModel->swapYZ());
        profilesModel->setCurrent(0); // Blender overrides sensitivity already
        QTRY_VERIFY(byName("overrideSensitivityCheck")->property("checked").toBool());
        QCOMPARE(byName("sensitivitySpin")->property("value").toInt(), 200);
    }

    void profilesTabDefaultDropDownChoosesTheFallbackProfile()
    {
        selectProfilesTab();
        auto *combo = byName("defaultCombo");
        QVERIFY(combo);
        QCOMPARE(combo->property("currentIndex").toInt(), 0); // none
        QVERIFY(combo->setProperty("currentIndex", 2));
        QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 2));
        QTRY_COMPARE(profilesModel->defaultProfile(), QStringLiteral("freecad"));
        profilesModel->setDefaultProfile(QString());
        QTRY_COMPARE(combo->property("currentIndex").toInt(), 0); // follows the model
    }

    void withoutTheDaemonTheTabSaysSoAndCannotPickWindows()
    {
        selectProfilesTab();
        QVERIFY(byName("daemonMissingMessage")->property("visible").toBool());
        QVERIFY(!byName("pickWindowButton")->property("enabled").toBool());
    }

    void aPickedWindowIsAddedToTheSelectedProfile()
    {
        selectProfilesTab();
        profilesModel->setCurrent(1); // FreeCAD: matches class "FreeCAD" only
        QVERIFY(profilesModel->currentAppIds().isEmpty());
        // The daemon link announces the window the user switched to.
        QMetaObject::invokeMethod(daemonLink, "windowPicked", Q_ARG(QString, QStringLiteral("org.kde.konsole")),
                                  Q_ARG(QString, QStringLiteral("konsole")), Q_ARG(QString, QStringLiteral("~")));
        QTRY_COMPARE(profilesModel->currentAppIds(), QStringList{QStringLiteral("org.kde.konsole")});
        QVERIFY(profilesModel->currentClasses().contains(QStringLiteral("konsole")));
        QVERIFY(profilesModel->isDirty());
    }

    void aFailedProfileSaveIsShownOnTheTab()
    {
        selectProfilesTab();
        QVERIFY(!byName("profilesErrorMessage")->property("visible").toBool());
        profilesModel->setCurrentTitleRegex(QStringLiteral("(bad"));
        profilesModel->save();
        QTRY_VERIFY(byName("profilesErrorMessage")->property("visible").toBool());
    }

    /// Renders the pictures used in README.md. Skipped unless KSM_DOC_SCREENSHOT_DIR is set; run it on a
    /// real display (QT_QPA_PLATFORM=wayland, QT_SCALE_FACTOR=2) so Qt Quick 3D renders for real.
    void rendersDocumentationScreenshots()
    {
        const QString out = qEnvironmentVariable("KSM_DOC_SCREENSHOT_DIR");
        if (out.isEmpty()) QSKIP("set KSM_DOC_SCREENSHOT_DIR to render the README pictures");

        // Realistic data: the real device's name, button actions and axis sensitivities, a few profiles.
        server.setStringReply(DevName, "3Dconnexion SpaceMouse Wireless");
        server.setStringReply(DevPath, "/dev/input/event31");
        server.config.bnAction[0] = 4; // disable rotation
        server.config.bnAction[1] = 5; // disable translation
        server.config.axisSens = {0.5f, 0.5f, 0.5f, 0.75f, 0.75f, 0.75f};
        server.config.led = 2;
        server.config.repeat = -1;
        server.config.nButtons = 2; // the real device has two
        core->reconnect();
        QTRY_VERIFY(core->hasDevice());
        QTRY_COMPARE(core->deviceName(), QStringLiteral("3Dconnexion SpaceMouse Wireless"));
        model->revert();
        {
            auto mk = [](const char *id, const char *name, const QStringList &apps, const QStringList &classes) {
                Profile p;
                p.id = QString::fromLatin1(id); p.name = QString::fromLatin1(name); p.appIds = apps; p.classes = classes;
                return p;
            };
            Profile blender = mk("blender", "Blender", {QStringLiteral("org.blender.Blender")}, {QStringLiteral("blender")});
            blender.motion.sensitivity = 1.5;
            Profile freecad = mk("freecad", "FreeCAD", {QStringLiteral("org.freecad.FreeCAD")}, {QStringLiteral("FreeCAD")});
            freecad.motion.swapYZ = true;
            Profile orca = mk("orca-slicer", "Orca Slicer", {QStringLiteral("orca-slicer")}, {QStringLiteral("orca-slicer")});
            orca.motion.sensitivity = 0.3;
            orca.motion.invert = std::array<bool, 6>{false, false, false, false, true, false};
            orca.buttons.setAction(0, *Action::fromMacroText(QStringLiteral("ctrl+a; wait 100; a")));  // arrange the plate
            orca.buttons.setAction(1, *Action::fromKeyText(QStringLiteral("ctrl+z"), false));
            Profile kicad = mk("kicad", "KiCad", {QStringLiteral("org.kicad.kicad")}, {});
            kicad.motion.axisSensitivity = std::array<double, 6>{0.6, 0.6, 0.6, 0.4, 0.4, 0.4};
            QString err;
            QVERIFY(ProfileStore::save(profDir.filePath(QStringLiteral("p.json")), ProfileSet{{blender, freecad, orca, kicad}, {}}, &err));
            QVERIFY(profilesModel->load());
            profilesModel->setCurrent(2);
        }
        // A stand-in for the running daemon, so the Profiles page shows its real state (no warning banner,
        // "active now" on the matching profile, the window picker enabled).
        ProfileEngine docEngine;
        docEngine.setStorePath(profDir.filePath(QStringLiteral("p.json")));
        QVERIFY(docEngine.reload());
        DaemonDBus docDbus(core);
        docDbus.setProfileEngine(&docEngine);
        const QString svc = QStringLiteral("org.kde.kspacemouse.docshots%1").arg(QCoreApplication::applicationPid());
        QVERIFY(docDbus.registerOn(QDBusConnection::sessionBus(), svc));
        daemonLink->setService(svc);
        daemonLink->start();
        QTRY_VERIFY(daemonLink->isRunning());
        docEngine.setActiveWindow({QStringLiteral("orca-slicer"), QStringLiteral("orca-slicer"), QStringLiteral("Plate 1")});
        QTRY_COMPARE(daemonLink->activeProfile(), QStringLiteral("orca-slicer"));

        // The web bridge as a user sees it: on, and driving Onshape. Uses the real address, so it needs 127.51.68.120:8181 free.
        QTemporaryDir bridgeDir;
        BridgeService docBridge(core);
        docBridge.setSettingsPath(bridgeDir.filePath(QStringLiteral("bridge.json")));
        docBridge.setCertificateDir(bridgeDir.filePath(QStringLiteral("certs")));
        docDbus.setBridgeService(&docBridge);
        docBridge.load();
        docBridge.setEnabled(true);
        QCOMPARE(docBridge.state(), BridgeService::State::Listening);
        Browser docPage(QStringLiteral("https://cad.onshape.com"));
        docPage.name = QStringLiteral("Onshape");
        docPage.commands = sampleOnshapeCommands(); // so the Buttons section has something to show
        docPage.open(docBridge.port(), true, QStringLiteral("127.51.68.120"));
        QTRY_COMPARE(docBridge.activeClientCount(), 1);
        QTRY_VERIFY(daemonLink->bridgeAvailable() && daemonLink->bridgeActiveClients() == 1);

        auto *tabs = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs"));
        auto shot = [&](const char *, int tab, int height) {
            view->resize(700, height);
            tabs->setProperty("currentIndex", tab);
            QTest::qWait(900);
        };
        auto save = [&](const char *name) {
            QVERIFY(view->grabWindow().save(QStringLiteral("%1/%2.png").arg(out, QString::fromLatin1(name))));
        };

        // Test tab: the puck pushed and twisted, button 1 held
        shot("test", 1, 330);
        server.sendMotion(160, -90, 230, 70, -150, 45);
        server.sendRawButton(0, true);
        QTest::qWait(300);
        save("tab-test");
        server.sendRawButton(0, false);

        // 3D view: a calm pose and a slightly tilted puck
        server.sendMotion(0, 0, 0, 100, 60, -70);
        shot("view3d", 2, 660);
        QTest::qWait(700);
        auto *nav = view->rootObject()->findChild<QObject *>(QStringLiteral("viewNavigator"));
        QVERIFY(nav);
        nav->setProperty("position", QVector3D(0.0f, 0.0f, 0.0f));
        nav->setProperty("rotation", QQuaternion()); // the default isometric view, as a CAD program resets to
        QTest::qWait(150);
        save("tab-3d-view");
        server.sendMotion(0, 0, 0, 0, 0, 0);

        shot("motion", 3, 700);
        save("tab-motion");
        shot("buttons", 4, 430);
        save("tab-buttons");
        shot("profiles", 5, 1290);
        save("tab-profiles");
        server.sendMotion(0, 0, 0, 90, 40, -60);
        shot("device", 6, 520);
        save("tab-device");
        shot("bridge", 7, 1040);
        save("tab-bridge");
        server.sendMotion(0, 0, 0, 0, 0, 0);

        // Actions tab: buttons of a device with four buttons, none bound by spacenavd, one of each kind of action
        for (auto &a : server.config.bnAction) a = 0;
        for (auto &k : server.config.kbMap) k = 0;
        server.config.nButtons = 4;
        core->reconnect();
        QTRY_VERIFY(core->hasDevice());
        model->revert();
        QTRY_VERIFY(model->keyMap().value(2).toInt() == 0);
        struct NoSender : InputSender {
            bool available() override { return true; }
            QString error() const override { return {}; }
            void press(int) override {}
            void release(int) override {}
        } quiet;
        ActionEngine docActions(core, &quiet);
        docActions.setSettingsPath(bridgeDir.filePath(QStringLiteral("actions.json")));
        docDbus.setActionEngine(&docActions);
        docActions.setAction(0, *Action::fromKeyText(QStringLiteral("ctrl+shift+z"), false));
        docActions.setAction(1, *Action::fromJson(QJsonDocument::fromJson(R"({"type":"scroll","direction":"down","notches":3,"hold":true})").object()));
        docActions.setAction(2, *Action::fromCommandText(QStringLiteral("notify-send \"Plate sliced\" \"Ready to print\"")));
        docActions.setAction(3, *Action::fromMacroText(QStringLiteral("ctrl+a; wait 100; ctrl+c; click left")));
        QTRY_VERIFY(daemonLink->actionsAvailable());
        QTRY_COMPARE(daemonLink->buttonActions().size(), 4);
        shot("actions", 8, 500);
        QTest::qWait(400);
        save("tab-actions");

        // Overview tab: everything healthy, the bridge driving Onshape, a profile active, button actions ready
        shot("overview", 0, 440);
        QTest::qWait(400);
        save("tab-overview");
        docDbus.setActionEngine(nullptr);
        QDBusConnection::sessionBus().unregisterService(svc);
    }

    /// A Texture whose sourceItem is a live QML item gets attached to the window by Qt Quick 3D; tearing the page down
    /// destroys it after its window and crashes in QQuickItem::~QQuickItem (found in System Settings). The device model
    /// must therefore use plain image textures only.
    void no3DTextureUsesALiveItemAsItsSource()
    {
        auto *tabs = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs"));
        QVERIFY(tabs->setProperty("currentIndex", 6)); // the Device tab loads Device3D
        auto *loader = byName("deviceLoader");
        QTRY_VERIFY(loader->property("status").toInt() != 2);
        if (loader->property("status").toInt() != 1) QSKIP("Qt Quick 3D is not usable in this environment");
        auto *device = loader->property("item").value<QObject *>();
        QVERIFY(device);
        int textures = 0;
        std::function<void(QObject *)> walk = [&](QObject *o) {
            if (o->metaObject()->className() == QByteArray("QQuick3DTexture")) {
                ++textures;
                QVERIFY2(o->property("sourceItem").value<QObject *>() == nullptr, "a Texture uses a live item as its source");
            }
            for (QObject *c : o->children()) walk(c);
        };
        walk(device);
        QVERIFY2(textures >= 1, "the lettering should be an image texture; none found");
    }

    /// Regression: leaving the module while a 3D view is showing used to crash in QQuickItem::~QQuickItem (a
    /// texture's source item being destroyed after its window). Opens and tears down repeatedly, both with the
    /// window first and with the QML tree first, as System Settings does. Meaningful on a real display
    /// (QT_QPA_PLATFORM=wayland); on the offscreen software backend it only checks nothing breaks.
    void tearingDownWhile3DViewsAreShownDoesNotCrash()
    {
        const int rounds = qEnvironmentVariableIntValue("KSM_TEARDOWN_ROUNDS") > 0 ? qEnvironmentVariableIntValue("KSM_TEARDOWN_ROUNDS") : 3;
        for (int round = 0; round < rounds; ++round) {
            for (int tab : {2, 6}) {            // 3D View (scene + small device) and Device (device model)
                for (bool qmlFirst : {false, true}) {
                    std::unique_ptr<QQuickView> v(makeView());
                    QVERIFY(v);
                    auto *tabs = v->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs"));
                    QVERIFY(tabs);
                    tabs->setProperty("currentIndex", tab);
                    QTest::qWait(600); // let the 3D parts load and render a few frames
                    if (qmlFirst) delete v->rootObject();
                    v.reset();
                    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
                }
            }
        }
        QVERIFY(true);
    }

    void rendersGamepadScreenshotsWhenAsked()
    {
        const QString out = qEnvironmentVariable("KSM_SCREENSHOT_DIR");
        if (out.isEmpty()) QSKIP("set KSM_SCREENSHOT_DIR to render PNGs");
        NEED_BUS();
        auto rig = startJoystickDaemon();
        QVERIFY(rig);
        QTRY_VERIFY(daemonLink->joystickAvailable());
        profilesModel->setCurrent(0);
        profilesModel->setJoystickEnabled(true);
        profilesModel->setJoystickButtonOwned(1, false);
        model->setGrab(false);
        selectGamepadTab();
        QTest::qWait(300);
        QVERIFY(view->grabWindow().save(QStringLiteral("%1/kcm_gamepad.png").arg(out)));
        selectProfilesTab();
        QTest::qWait(300);
        QVERIFY(view->grabWindow().save(QStringLiteral("%1/kcm_profiles_joystick.png").arg(out)));
    }

    void rendersScreenshotWhenAsked()
    {
        const QString out = qEnvironmentVariable("KSM_SCREENSHOT_DIR");
        if (out.isEmpty()) QSKIP("set KSM_SCREENSHOT_DIR to render PNGs");
        auto *tabs = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("tabs"));
        const char *names[] = {"test", "view3d", "motion", "buttons", "profiles", "device"};
        for (int i = 0; i < 6; ++i) {
            tabs->setProperty("currentIndex", i + 1);
            if (i == 0) server.sendMotion(200, -100, 0, 0, 350, 0);
            QTest::qWait(300);
            QVERIFY(view->grabWindow().save(QStringLiteral("%1/kcm_%2.png").arg(out, QString::fromLatin1(names[i]))));
        }
    }
};

QTEST_MAIN(TstKcmQml)
#include "tst_kcmqml.moc"
