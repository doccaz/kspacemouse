// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "fakespnavserver.h"
#include "spnavconfig.h"

#include <QSignalSpy>
#include <QTest>
#include <optional>

using namespace Spnav;

class TstSpnavConfig : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    SpnavClient *client = nullptr;
    SpnavConfig *cfg = nullptr;

private Q_SLOTS:
    void initTestCase() { QVERIFY(server.listen()); }
    void init()
    {
        server.requests.clear();
        server.protocolVersion = 1;
        server.config = {};
        server.useConfigModel();
        client = new SpnavClient(this);
        cfg = new SpnavConfig(client, this);
        QSignalSpy spy(client, &SpnavClient::connected);
        client->connectToDaemon(server.path());
        QVERIFY(spy.wait(2000));
    }
    void cleanup() { delete cfg; delete client; }

    void loadReadsEverythingIntoASnapshot()
    {
        auto &m = server.config;
        m.sens = 1.5f; m.axisSens = {1, 2, 3, 4, 5, 6}; m.deadzone = {1, 2, 3, 4, 5, 6};
        m.invert = {1, 0, 1, 0, 0, 1}; m.axisMap = {5, 4, 3, 2, 1, 0};
        m.bnMap[0] = 1; m.bnMap[1] = 0; m.bnAction[1] = 2; m.kbMap[0] = 0x41;
        m.swapYZ = 1; m.led = 2; m.grab = 0; m.repeat = 300;
        auto snap = load();
        QVERIFY(snap.has_value());
        QCOMPARE(snap->sensitivity, 1.5f);
        QCOMPARE(snap->axisSensitivity[5], 6.0f);
        QCOMPARE(snap->deadzone[2], 3);
        QCOMPARE(snap->invert, 0b100101); // bit i == axis i
        QCOMPARE(snap->axisMap[0], 5);
        QCOMPARE(snap->buttonMap.size(), 2);
        QCOMPARE(snap->buttonMap[0], 1);
        QCOMPARE(snap->buttonAction[1], 2);
        QCOMPARE(snap->keyMap[0], 0x41);
        QCOMPARE(snap->swapYZ, true);
        QCOMPARE(snap->led, SpnavConfig::LedAuto);
        QCOMPARE(snap->grab, false);
        QCOMPARE(snap->repeatMs, 300);
        QCOMPARE(snap->numAxes, 6);
    }

    void loadFailsAsAWholeWhenAnyReadFails()
    {
        server.config.failReq = GcfgDeadzone;
        QVERIFY(!load().has_value());
    }

    void loadFailsWhenDisconnected()
    {
        server.dropClient();
        QSignalSpy dis(client, &SpnavClient::disconnected);
        QVERIFY(dis.wait(1000));
        QVERIFY(!load().has_value());
    }

    void setSensitivityEncodesFloatBits()
    {
        QVERIFY(set([&](auto cb) { cfg->setSensitivity(2.5f, this, cb); }));
        QCOMPARE(server.config.sens, 2.5f);
    }

    void setAxisSensitivitySendsAllSixAxes()
    {
        QVERIFY(set([&](auto cb) { cfg->setAxisSensitivity({0.5f, 1, 1.5f, 2, 2.5f, 3}, this, cb); }));
        QCOMPARE(server.config.axisSens[2], 1.5f);
        QCOMPARE(server.config.axisSens[5], 3.0f);
    }

    void setInvertMapsBitsToAxes()
    {
        QVERIFY(set([&](auto cb) { cfg->setInvert(0b101010, this, cb); }));
        QCOMPARE(server.config.invert, (std::array<int, 6>{0, 1, 0, 1, 0, 1}));
    }

    void perAxisAndPerButtonSetters()
    {
        QVERIFY(set([&](auto cb) { cfg->setDeadzone(3, 17, this, cb); }));
        QCOMPARE(server.config.deadzone[3], 17);
        QVERIFY(set([&](auto cb) { cfg->setAxisMap(0, 4, this, cb); }));
        QCOMPARE(server.config.axisMap[0], 4);
        QVERIFY(set([&](auto cb) { cfg->setButtonMap(1, 0, this, cb); }));
        QCOMPARE(server.config.bnMap[1], 0);
        QVERIFY(set([&](auto cb) { cfg->setButtonAction(0, SpnavConfig::ActionSensInc, this, cb); }));
        QCOMPARE(server.config.bnAction[0], 2);
        QVERIFY(set([&](auto cb) { cfg->setKeyMap(1, 0x20, this, cb); }));
        QCOMPARE(server.config.kbMap[1], 0x20);
    }

    void scalarSetters()
    {
        QVERIFY(set([&](auto cb) { cfg->setSwapYZ(true, this, cb); }));
        QCOMPARE(server.config.swapYZ, 1);
        QVERIFY(set([&](auto cb) { cfg->setLed(SpnavConfig::LedOff, this, cb); }));
        QCOMPARE(server.config.led, 0);
        QVERIFY(set([&](auto cb) { cfg->setGrab(false, this, cb); }));
        QCOMPARE(server.config.grab, 0);
        QVERIFY(set([&](auto cb) { cfg->setRepeat(125, this, cb); }));
        QCOMPARE(server.config.repeat, 125);
    }

    void invalidIndexIsRejectedLocallyWithoutTraffic()
    {
        bool called = false, ok = true;
        cfg->setDeadzone(9, 1, this, [&](bool r) { called = true; ok = r; });
        QTRY_VERIFY(called);
        QVERIFY(!ok);
        QCOMPARE(server.requests.size(), size_t(0));
    }

    void daemonRejectionIsReportedToCaller()
    {
        server.config.failReq = ScfgLed;
        QVERIFY(!set([&](auto cb) { cfg->setLed(SpnavConfig::LedOn, this, cb); }));
    }

    void saveRestoreAndResetIssueTheRightRequests()
    {
        QVERIFY(set([&](auto cb) { cfg->save(this, cb); }));
        QVERIFY(set([&](auto cb) { cfg->restore(this, cb); }));
        server.config.sens = 9;
        QVERIFY(set([&](auto cb) { cfg->reset(this, cb); }));
        QCOMPARE(server.config.saves, 1);
        QCOMPARE(server.config.restores, 1);
        QCOMPARE(server.config.resets, 1);
        QCOMPARE(server.config.sens, 1.0f);
    }

    void externalConfigEventsAreForwarded()
    {
        QSignalSpy spy(cfg, &SpnavConfig::externallyChanged);
        server.sendCfgEvent(GcfgSens);
        QTRY_COMPARE(spy.count(), 1);
    }

private:
    std::optional<SpnavConfig::Snapshot> load()
    {
        bool done = false;
        std::optional<SpnavConfig::Snapshot> out;
        cfg->load(this, [&](std::optional<SpnavConfig::Snapshot> s) { out = std::move(s); done = true; });
        [&] { QTRY_VERIFY_WITH_TIMEOUT(done, 3000); }();
        return out;
    }
    template<class F> bool set(F f)
    {
        bool done = false, ok = false;
        f([&](bool r) { ok = r; done = true; });
        [&] { QTRY_VERIFY_WITH_TIMEOUT(done, 2000); }();
        return ok;
    }
};

QTEST_GUILESS_MAIN(TstSpnavConfig)
#include "tst_spnavconfig.moc"
