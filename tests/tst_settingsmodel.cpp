// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "daemoncore.h"
#include "fakespnavserver.h"
#include "settingsmodel.h"

#include <QSignalSpy>
#include <QTest>
#include <algorithm>

using namespace Spnav;

class TstSettingsModel : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    DaemonCore *core = nullptr;
    SettingsModel *model = nullptr;

    bool sentRequest(quint32 req) const
    {
        return std::any_of(server.requests.begin(), server.requests.end(), [req](const auto &r) { return r.req == req; });
    }
    bool applyAndWait()
    {
        QSignalSpy spy(model, &SettingsModel::finished);
        model->apply();
        if (!spy.wait(3000)) return false;
        return spy.takeFirst().at(0).toBool();
    }

private Q_SLOTS:
    void init()
    {
        QVERIFY(server.listen());
        server.config = {};
        server.config.sens = 1.5f;
        server.config.deadzone = {1, 2, 3, 4, 5, 6};
        server.config.invert = {0, 1, 0, 0, 0, 1};
        server.config.nButtons = 4;
        server.config.usbVendor = 0x256f;
        server.config.usbProduct = 0xc63a;
        server.useConfigModel();
        server.setStringReply(DevName, "SpaceMouse Test");
        server.setStringReply(DevPath, "/dev/input/event7");
        server.config.repeat = -1;
        core = new DaemonCore(this);
        core->setSocketPath(server.path());
        core->setReconnectInterval(50);
        model = new SettingsModel(core, this);
        core->start();
        QTRY_VERIFY(model->isLoaded());
        server.requests.clear();
    }
    void cleanup() { delete model; delete core; model = nullptr; core = nullptr; server.stopListening(); }

    void loadsSettingsOnConnect()
    {
        QVERIFY(model->isAvailable());
        QVERIFY(!model->isDirty());
        QCOMPARE(model->sensitivity(), 1.5);
        QCOMPARE(model->deadzone().value(2).toInt(), 3);
        QCOMPARE(model->inverted().value(1).toBool(), true);
        QCOMPARE(model->inverted().value(0).toBool(), false);
        QCOMPARE(model->deviceName(), QStringLiteral("SpaceMouse Test"));
    }

    void exposesTheUsbIdAndAFriendlyModelName()
    {
        QTRY_COMPARE(model->usbId(), QStringLiteral("256f:c63a"));
        QCOMPARE(model->modelName(), QStringLiteral("3Dconnexion SpaceMouse Wireless Bluetooth Edition"));
    }

    void exposesDeviceDetails()
    {
        QTRY_COMPARE(model->devicePath(), QStringLiteral("/dev/input/event7"));
        QCOMPARE(model->numAxes(), 6);
    }

    void repeatIntervalIsEditedAndApplied()
    {
        QCOMPARE(model->repeatMs(), -1); // daemon default: key repeat off
        model->setRepeatMs(300);
        QVERIFY(model->isDirty());
        QVERIFY(applyAndWait());
        QCOMPARE(server.config.repeat, 300);
        int reqs = 0;
        for (const auto &r : server.requests) reqs += r.req == ScfgRepeat;
        QCOMPARE(reqs, 1);
        model->setRepeatMs(-1);
        QVERIFY(applyAndWait());
        QCOMPARE(server.config.repeat, -1);
        model->setRepeatMs(-5); // below the "off" sentinel: rejected
        QCOMPARE(model->repeatMs(), -1);
    }

    void editingMarksDirtyAndEditingBackClearsIt()
    {
        QSignalSpy dirty(model, &SettingsModel::dirtyChanged);
        model->setSensitivity(2.0);
        QVERIFY(model->isDirty());
        QCOMPARE(dirty.count(), 1);
        model->setSensitivity(1.5);
        QVERIFY(!model->isDirty());
    }

    void editsAreNotSentUntilApplied()
    {
        model->setSensitivity(3.0);
        model->setDeadzoneAt(0, 9);
        QTest::qWait(100);
        QCOMPARE(server.requests.size(), size_t(0));
        QCOMPARE(server.config.sens, 1.5f);
    }

    void applySendsOnlyWhatChanged()
    {
        model->setSensitivity(2.0);
        QVERIFY(applyAndWait());
        QVERIFY(sentRequest(ScfgSens));
        QVERIFY(!sentRequest(ScfgDeadzone));
        QVERIFY(!sentRequest(ScfgInvert));
        QVERIFY(!sentRequest(ScfgSensAxis));
        QVERIFY(!sentRequest(ScfgSwapYZ));
        QVERIFY(!sentRequest(ScfgLed));
        QVERIFY(!sentRequest(ScfgGrab));
        QVERIFY(!sentRequest(CfgSave)); // apply is live-only
        QCOMPARE(server.config.sens, 2.0f);
        QVERIFY(!model->isDirty());
        QVERIFY(model->needsSave()); // live in the daemon, but not yet written to its config file
    }

    void applyWritesPerAxisInvertDeadzoneAndSwitches()
    {
        model->setAxisSensitivityAt(3, 2.5);
        model->setDeadzoneAt(1, 11);
        model->setInvertedAt(0, true);
        model->setInvertedAt(1, false);
        model->setSwapYZ(true);
        model->setLed(0);
        model->setGrab(false);
        QVERIFY(applyAndWait());
        QCOMPARE(server.config.axisSens[3], 2.5f);
        QCOMPARE(server.config.deadzone[1], 11);
        QCOMPARE(server.config.invert, (std::array<int, 6>{1, 0, 0, 0, 0, 1}));
        QCOMPARE(server.config.swapYZ, 1);
        QCOMPARE(server.config.led, 0);
        QCOMPARE(server.config.grab, 0);
    }

    void saveAppliesThenPersists()
    {
        model->setSensitivity(0.5);
        QSignalSpy spy(model, &SettingsModel::finished);
        model->save();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), true);
        QCOMPARE(server.config.sens, 0.5f);
        QCOMPARE(server.config.saves, 1);
        QVERIFY(!model->isDirty());
        QVERIFY(!model->needsSave());
    }

    void saveWithNothingChangedDoesNothing()
    {
        QSignalSpy spy(model, &SettingsModel::finished);
        model->save();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(server.config.saves, 0);
    }

    void failedApplyReportsErrorAndKeepsEditsDirty()
    {
        server.config.failReq = ScfgDeadzone;
        model->setDeadzoneAt(0, 20);
        QSignalSpy spy(model, &SettingsModel::finished);
        model->apply();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QVERIFY(!spy.at(0).at(1).toString().isEmpty());
        QVERIFY(model->isDirty());
        QCOMPARE(model->deadzone().value(0).toInt(), 20); // user's edit is not thrown away
    }

    void revertDiscardsEdits()
    {
        model->setSensitivity(4.0);
        model->setInvertedAt(2, true);
        QSignalSpy spy(model, &SettingsModel::finished);
        model->revert();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(model->sensitivity(), 1.5);
        QCOMPARE(model->inverted().value(2).toBool(), false);
        QVERIFY(!model->isDirty());
    }

    void resetToDefaultsResetsDaemonAndMarksPendingPersist()
    {
        QSignalSpy spy(model, &SettingsModel::finished);
        model->resetToDefaults();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(server.config.resets, 1);
        QCOMPARE(model->sensitivity(), 1.0);
        QVERIFY(!model->isDirty());
        QVERIFY(model->needsSave()); // defaults are live but not yet written to the config file
        spy.clear();
        model->save();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(server.config.saves, 1);
        QVERIFY(!model->needsSave());
    }

    void restoreSavedReloadsTheConfigFileAndDropsLiveChanges()
    {
        model->setSensitivity(3.0);
        QVERIFY(applyAndWait());
        QVERIFY(model->needsSave());
        QSignalSpy spy(model, &SettingsModel::finished);
        model->restoreSaved();
        QTRY_COMPARE(spy.count(), 1);
        QVERIFY(spy.at(0).at(0).toBool());
        QCOMPARE(server.config.restores, 1);
        QVERIFY(!model->isDirty());
        QVERIFY(!model->needsSave()); // live state now equals what is on disk
    }

    void restoreSavedWhenDaemonDownFailsCleanly()
    {
        server.stopListening();
        QTRY_VERIFY(!model->isAvailable());
        QSignalSpy spy(model, &SettingsModel::finished);
        model->restoreSaved();
        QTRY_COMPARE(spy.count(), 1);
        QVERIFY(!spy.at(0).at(0).toBool());
    }

    void unavailableWhenDaemonGoesAway()
    {
        server.stopListening();
        QTRY_VERIFY(!model->isAvailable());
        model->setSensitivity(2.0);
        QSignalSpy spy(model, &SettingsModel::finished);
        model->apply();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
    }

    void externalChangeReloadsWhenClean()
    {
        server.config.sens = 3.0f;
        server.sendCfgEvent(GcfgSens);
        QTRY_COMPARE(model->sensitivity(), 3.0);
    }

    void externalChangeDoesNotClobberLocalEdits()
    {
        model->setSensitivity(2.0);
        server.config.sens = 3.0f;
        server.sendCfgEvent(GcfgSens);
        QTest::qWait(250);
        QCOMPARE(model->sensitivity(), 2.0);
    }

    void loadsButtonSettings()
    {
        server.config.bnMap = {};
        server.config.bnMap[0] = 3; server.config.bnMap[3] = 0;
        server.config.bnAction[1] = 2;
        server.config.kbMap[2] = 0xffbe; // F1
        QSignalSpy spy(model, &SettingsModel::finished);
        model->revert();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(model->buttonCount(), 4);
        QCOMPARE(model->buttonMap().value(0).toInt(), 3);
        QCOMPARE(model->buttonAction().value(1).toInt(), 2);
        QCOMPARE(model->keyMap().value(2).toInt(), 0xffbe);
        QCOMPARE(model->buttonMap().size(), 4);
    }

    void buttonEditsApplyOnlyWhatChanged()
    {
        model->setButtonActionAt(1, 3);
        model->setButtonMapAt(2, 1);
        model->setKeyMapAt(0, 0x61);
        QVERIFY(model->isDirty());
        QVERIFY(applyAndWait());
        QCOMPARE(server.config.bnAction[1], 3);
        QCOMPARE(server.config.bnMap[2], 1);
        QCOMPARE(server.config.kbMap[0], 0x61);
        int actionReqs = 0, mapReqs = 0, keyReqs = 0;
        for (const auto &r : server.requests) {
            actionReqs += r.req == ScfgBnAction; mapReqs += r.req == ScfgBnMap; keyReqs += r.req == ScfgKbMap;
        }
        QCOMPARE(actionReqs, 1);
        QCOMPARE(mapReqs, 1);
        QCOMPARE(keyReqs, 1);
        QVERIFY(!model->isDirty());
    }

    void axisRemapSwapsWithTheAxisThatHeldTheTarget()
    {
        QCOMPARE(model->axisMap(), (QVariantList{0, 1, 2, 3, 4, 5}));
        model->setAxisMapAt(0, 3); // device axis 0 now drives output 3; whoever drove 3 takes over 0
        QCOMPARE(model->axisMap(), (QVariantList{3, 1, 2, 0, 4, 5}));
        QVERIFY(model->isDirty());
        QVERIFY(applyAndWait());
        QCOMPARE(server.config.axisMap, (std::array<int, 6>{3, 1, 2, 0, 4, 5}));
        int reqs = 0;
        for (const auto &r : server.requests) reqs += r.req == ScfgAxisMap;
        QCOMPARE(reqs, 2);
        QVERIFY(!model->isDirty());
    }

    void invalidAxisRemapIsIgnored()
    {
        model->setAxisMapAt(6, 1);
        model->setAxisMapAt(-1, 1);
        model->setAxisMapAt(0, 6);
        model->setAxisMapAt(0, -1);
        model->setAxisMapAt(2, 2); // already there
        QVERIFY(!model->isDirty());
    }

    void globalDeadzoneSetsEveryAxis()
    {
        model->setAllDeadzones(9);
        QCOMPARE(model->deadzone(), (QVariantList{9, 9, 9, 9, 9, 9}));
        QVERIFY(applyAndWait());
        for (int v : server.config.deadzone) QCOMPARE(v, 9);
        model->setAllDeadzones(-3); // rejected
        QCOMPARE(model->deadzone().value(0).toInt(), 9);
    }

    void invalidButtonEditsAreIgnored()
    {
        model->setButtonActionAt(1, 99);   // no such action
        model->setButtonActionAt(9, 1);    // no such button
        model->setButtonMapAt(0, 9);       // maps to a non-existent button
        model->setKeyMapAt(-1, 1);
        QVERIFY(!model->isDirty());
    }

    void buttonEditsCanBeReverted()
    {
        model->setButtonActionAt(0, 1);
        QVERIFY(model->isDirty());
        QSignalSpy spy(model, &SettingsModel::finished);
        model->revert();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(model->buttonAction().value(0).toInt(), 0);
        QVERIFY(!model->isDirty());
    }

    void keyMapRejectedByDaemonStaysDirty()
    {
        server.config.failReq = ScfgKbMap; // e.g. spacenavd built without X11 support
        model->setKeyMapAt(1, 0x62);
        QSignalSpy spy(model, &SettingsModel::finished);
        model->apply();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QVERIFY(model->isDirty());
    }

    void keysymNamesRoundTrip()
    {
        QCOMPARE(model->keysymName(0x61), QStringLiteral("a"));
        QCOMPARE(model->keysymName(0xffbe), QStringLiteral("F1"));
        QCOMPARE(model->keysymName(0), QString());
        QCOMPARE(model->keysymFromName(QStringLiteral("F1")), 0xffbe);
        QCOMPARE(model->keysymFromName(QStringLiteral("space")), 0x20);
        QCOMPARE(model->keysymFromName(QStringLiteral("definitely-not-a-key")), 0);
        QCOMPARE(model->keysymFromName(QString()), 0);
    }

    void motionIsNormalizedAndClamped()
    {
        QSignalSpy spy(model, &SettingsModel::motionChanged);
        server.sendMotion(350, -350, 175, 700, -9999, 0);
        QTRY_VERIFY(spy.count() >= 1);
        const QVariantList m = model->motion();
        QCOMPARE(m.size(), 6);
        QCOMPARE(m[0].toDouble(), 1.0);
        QCOMPARE(m[1].toDouble(), -1.0);
        QCOMPARE(m[2].toDouble(), 0.5);
        QCOMPARE(m[3].toDouble(), 1.0);   // clamped
        QCOMPARE(m[4].toDouble(), -1.0);  // clamped
        QCOMPARE(m[5].toDouble(), 0.0);
    }

    void motionBurstsAreCoalescedButTheLastValueArrives()
    {
        // The puck reports ~100+ events/s; every motionChanged re-evaluates all the QML bindings.
        QSignalSpy spy(model, &SettingsModel::motionChanged);
        for (int i = 1; i <= 60; ++i) server.sendMotion(i, 0, 0, 0, 0, 0);
        server.sendMotion(350, 0, 0, 0, 0, 0);
        QTRY_COMPARE(model->motion()[0].toDouble(), 1.0);
        QTest::qWait(60);
        QVERIFY2(spy.count() < 20, qPrintable(QString::number(spy.count())));
        QCOMPARE(model->motion()[0].toDouble(), 1.0);
    }

    void mappedButtonsStillLightTheirLamp()
    {
        // spacenavd sends no processed event for a button bound to an action or key, only the raw one.
        server.sendRawButton(0, true);
        QTRY_COMPARE(model->pressedButtons().size(), 1);
        server.sendButton(2, true); // a processed event alone must not light anything extra
        QTest::qWait(100);
        QCOMPARE(model->pressedButtons().size(), 1);
    }

    void pressedButtonsAreTracked()
    {
        server.sendRawButton(1, true);
        server.sendRawButton(3, true);
        QTRY_COMPARE(model->pressedButtons().size(), 2);
        server.sendRawButton(1, false);
        QTRY_COMPARE(model->pressedButtons().size(), 1);
        QCOMPARE(model->pressedButtons().value(0).toInt(), 3);
    }
};

QTEST_GUILESS_MAIN(TstSettingsModel)
#include "tst_settingsmodel.moc"
