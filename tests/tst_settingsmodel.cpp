// SPDX-License-Identifier: GPL-3.0-or-later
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
        server.useConfigModel();
        server.setStringReply(DevName, "SpaceMouse Test");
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

    void pressedButtonsAreTracked()
    {
        server.sendButton(1, true);
        server.sendButton(3, true);
        QTRY_COMPARE(model->pressedButtons().size(), 2);
        server.sendButton(1, false);
        QTRY_COMPARE(model->pressedButtons().size(), 1);
        QCOMPARE(model->pressedButtons().value(0).toInt(), 3);
    }
};

QTEST_GUILESS_MAIN(TstSettingsModel)
#include "tst_settingsmodel.moc"
