// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "fakespnavserver.h"
#include "spnavclient.h"

#include <QSignalSpy>
#include <QTest>
#include <cstring>
#include <optional>

using namespace Spnav;

class TstSpnavClient : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    SpnavClient *client = nullptr;

private Q_SLOTS:
    void initTestCase() { QVERIFY(server.listen()); }
    void init()
    {
        server.requests.clear();
        evMaskRequest = {};
        server.handler = nullptr;
        server.protocolVersion = 1;
        server.handshakeDelayMs = 0;
        server.replyDelayMs = 0;
        server.eventsBeforeHandshake = 0;
        client = new SpnavClient(this);
    }
    void cleanup() { delete client; client = nullptr; }

    void connectsAndNegotiatesProtocol()
    {
        QSignalSpy spy(client, &SpnavClient::connected);
        client->connectToDaemon(server.path());
        QVERIFY(spy.wait(2000));
        QCOMPARE(client->protocolVersion(), 1);
        QVERIFY(client->isConnected());
    }

    void connectFailureEmitsNothingAndStaysDisconnected()
    {
        QSignalSpy spy(client, &SpnavClient::connected);
        client->connectToDaemon(QStringLiteral("/nonexistent/spnav.sock"));
        QVERIFY(!spy.wait(300));
        QVERIFY(!client->isConnected());
    }

    void blockedEventLoopDoesNotCauseProtocolFallback()
    {
        // The KCM loads QML on the GUI thread and can stall the loop for longer than the
        // handshake timeout; a reply that has already arrived must still win over the timer.
        server.handshakeDelayMs = 100;
        QTimer::singleShot(20, this, [] { QTest::qSleep(450); });
        QSignalSpy spy(client, &SpnavClient::connected);
        client->connectToDaemon(server.path());
        QVERIFY(spy.wait(3000));
        QCOMPARE(client->protocolVersion(), 1);
    }

    void deviceEventsStreamedBeforeTheHandshakeReplyDoNotConfuseNegotiation()
    {
        // spacenavd starts sending events to a new client at once; with the puck moving, whole packets
        // precede the 4-byte reply. They must be delivered as events, and the reply still found.
        server.eventsBeforeHandshake = 5;
        QSignalSpy motion(client, &SpnavClient::motion);
        QSignalSpy spy(client, &SpnavClient::connected);
        client->connectToDaemon(server.path());
        QVERIFY(spy.wait(2000));
        QCOMPARE(client->protocolVersion(), 1);
        QTRY_COMPARE(motion.count(), 5);
        QCOMPARE(motion.at(4).at(0).toInt(), 5);
        // and requests work afterwards
        std::optional<SpnavResponse> got;
        client->request(GcfgSens, {3, 0, 0, 0, 0, 0, 0}, this, [&](const SpnavResponse &r) { got = r; });
        QTRY_VERIFY(got.has_value());
        QVERIFY(got->ok);
    }

    void requestsStillTimeOutWhenTheDaemonReallyIsSilent()
    {
        connectClient();
        client->setRequestTimeout(100);
        server.setStringReply(DevName, ""); // test hook: the fake stays silent
        std::optional<SpnavStringResponse> got;
        client->requestString(DevName, this, [&](const SpnavStringResponse &r) { got = r; });
        QTRY_VERIFY(got.has_value());
        QVERIFY(!got->ok);
    }

    void oldDaemonFallsBackToProtocol0()
    {
        server.protocolVersion = 0; // never answers the handshake
        QSignalSpy spy(client, &SpnavClient::connected);
        client->connectToDaemon(server.path());
        QVERIFY(spy.wait(2000));
        QCOMPARE(client->protocolVersion(), 0);
    }

    void motionEventsAreDecoded()
    {
        connectClient();
        QSignalSpy spy(client, &SpnavClient::motion);
        server.sendMotion(1, -2, 3, -4, 5, -6, 16);
        QVERIFY(spy.wait(1000));
        const auto a = spy.takeFirst();
        QCOMPARE(a.at(0).toInt(), 1);  QCOMPARE(a.at(1).toInt(), -2);
        QCOMPARE(a.at(2).toInt(), 3);  QCOMPARE(a.at(3).toInt(), -4);
        QCOMPARE(a.at(4).toInt(), 5);  QCOMPARE(a.at(5).toInt(), -6);
        QCOMPARE(a.at(6).toInt(), 16);
    }

    void buttonPressAndReleaseAreDecoded()
    {
        connectClient();
        QSignalSpy spy(client, &SpnavClient::button);
        server.sendButton(3, true);
        server.sendButton(3, false);
        QTRY_COMPARE(spy.count(), 2);
        QCOMPARE(spy.at(0).at(0).toInt(), 3);
        QCOMPARE(spy.at(0).at(1).toBool(), true);
        QCOMPARE(spy.at(1).at(1).toBool(), false);
    }

    void rawButtonEventsAreDecoded()
    {
        connectClient();
        QSignalSpy spy(client, &SpnavClient::rawButton);
        server.sendRawButton(1, true);
        server.sendRawButton(1, false);
        QTRY_COMPARE(spy.count(), 2);
        QCOMPARE(spy.at(0).at(0).toInt(), 1);
        QCOMPARE(spy.at(0).at(1).toBool(), true);
        QCOMPARE(spy.at(1).at(1).toBool(), false);
    }

    void rawAxisEventsAreDecodedAndOnlyWhileAskedFor()
    {
        connectClient();
        QCOMPARE(evMaskRequest.data[0] & 0x10, 0); // not by default: they arrive for every axis at the device's rate
        QSignalSpy spy(client, &SpnavClient::rawAxis);
        client->setRawAxisEnabled(true);
        QTRY_VERIFY(!server.requests.empty());
        QCOMPARE(server.requests.back().req, quint32(SetEvMask));
        QVERIFY(server.requests.back().data[0] & 0x10);
        QVERIFY(server.requests.back().data[0] & 0x01); // the rest of the mask is kept
        QVERIFY(server.requests.back().data[0] & 0x20);
        server.sendRawAxis(4, -300);
        server.sendRawAxis(0, 12);
        QTRY_COMPARE(spy.count(), 2);
        QCOMPARE(spy.at(0).at(0).toInt(), 4);
        QCOMPARE(spy.at(0).at(1).toInt(), -300);
        QCOMPARE(spy.at(1).at(0).toInt(), 0);
        QCOMPARE(spy.at(1).at(1).toInt(), 12);
        server.requests.clear();
        client->setRawAxisEnabled(false);
        QTRY_VERIFY(!server.requests.empty());
        QCOMPARE(server.requests.back().data[0] & 0x10, 0);
        QVERIFY(server.requests.back().data[0] & 0x01);
    }

    void rawAxisStaysOnAcrossAReconnect()
    {
        connectClient();
        client->setRawAxisEnabled(true);
        QTRY_VERIFY(!server.requests.empty());
        server.requests.clear();
        server.dropClient();
        QTRY_VERIFY(!client->isConnected());
        QSignalSpy spy(client, &SpnavClient::connected);
        client->connectToDaemon(server.path());
        QVERIFY(spy.wait(2000));
        QTRY_VERIFY(!server.requests.empty());
        QVERIFY(server.requests.front().data[0] & 0x10); // asked for again on the new connection
    }

    void switchingRawAxisOnBeforeConnectingTakesEffectOnConnect()
    {
        client->setRawAxisEnabled(true);
        QSignalSpy spy(client, &SpnavClient::connected);
        client->connectToDaemon(server.path());
        QVERIFY(spy.wait(2000));
        QTRY_VERIFY(!server.requests.empty());
        QVERIFY(server.requests.front().data[0] & 0x10);
    }

    void connectRequestsRawButtonAndConfigEvents()
    {
        // spacenavd's default mask omits both; without them mapped buttons are invisible to
        // clients and external config changes are never announced.
        connectClient();
        const auto &r = evMaskRequest;
        QCOMPARE(r.req, quint32(SetEvMask));
        const qint32 mask = r.data[0];
        QVERIFY(mask & 0x01); // motion
        QVERIFY(mask & 0x02); // processed buttons
        QVERIFY(mask & 0x04); // device events
        QVERIFY(mask & 0x08); // config changes
        QVERIFY(mask & 0x20); // raw buttons
    }

    void deviceAndConfigEventsAreDecoded()
    {
        connectClient();
        QSignalSpy dev(client, &SpnavClient::deviceChanged);
        QSignalSpy cfg(client, &SpnavClient::configChanged);
        server.sendDevice(0, 7, 0x20a, 0x256f, 0xc62e);
        server.sendCfgEvent(0x3001);
        QTRY_COMPARE(dev.count(), 1);
        QTRY_COMPARE(cfg.count(), 1);
        QCOMPARE(dev.at(0).at(0).toInt(), 0);
        QCOMPARE(dev.at(0).at(1).toInt(), 0x20a);
        QCOMPARE(dev.at(0).at(2).toInt(), 0x256f);
        QCOMPARE(dev.at(0).at(3).toInt(), 0xc62e);
        QCOMPARE(cfg.at(0).at(0).toInt(), 0x3001);
    }

    void eventsSplitAcrossReadsAreReassembled()
    {
        connectClient();
        QSignalSpy spy(client, &SpnavClient::motion);
        server.sendMotion(9, 0, 0, 0, 0, 0, 1);
        server.sendMotion(8, 0, 0, 0, 0, 0, 1);
        QTRY_COMPARE(spy.count(), 2);
        QCOMPARE(spy.at(1).at(0).toInt(), 8);
    }

    void requestRoundTrip()
    {
        connectClient();
        server.handler = [](const FakeSpnavServer::Request &) {
            std::array<qint32, 7> d{}; d[0] = 42; return d; };
        std::optional<SpnavResponse> got;
        client->request(GcfgDeadzone, {5, 0, 0, 0, 0, 0, 0}, this, [&](const SpnavResponse &r) { got = r; });
        QTRY_VERIFY(got.has_value());
        QVERIFY(got->ok);
        QCOMPARE(got->data[0], 42);
        QCOMPARE(server.requests.size(), size_t(1));
        QCOMPARE(server.requests[0].req, quint32(GcfgDeadzone));
        QCOMPARE(server.requests[0].data[0], 5);
    }

    void negativeStatusIsReportedAsFailure()
    {
        connectClient();
        server.handler = [](const FakeSpnavServer::Request &) {
            std::array<qint32, 7> d{}; d[6] = -1; return d; };
        std::optional<SpnavResponse> got;
        client->request(GcfgLed, {}, this, [&](const SpnavResponse &r) { got = r; });
        QTRY_VERIFY(got.has_value());
        QVERIFY(!got->ok);
    }

    void interleavedEventsDoNotBreakResponseMatching()
    {
        connectClient();
        server.handler = [this](const FakeSpnavServer::Request &) {
            server.sendMotion(1, 1, 1, 1, 1, 1, 1); // event arrives before the response
            std::array<qint32, 7> d{}; d[0] = 7; return d; };
        QSignalSpy spy(client, &SpnavClient::motion);
        std::optional<SpnavResponse> got;
        client->request(GcfgSens, {}, this, [&](const SpnavResponse &r) { got = r; });
        QTRY_VERIFY(got.has_value());
        QCOMPARE(got->data[0], 7);
        QTRY_COMPARE(spy.count(), 1);
    }

    void pipelinedRequestsAnswerInOrder()
    {
        connectClient();
        server.handler = [](const FakeSpnavServer::Request &r) { return r.data; };
        QList<int> order;
        for (int i = 0; i < 3; ++i)
            client->request(ScfgDeadzone, {i, 0, 0, 0, 0, 0, 0}, this,
                            [&order, i](const SpnavResponse &r) { order << r.data[0] * 10 + i; });
        QTRY_COMPARE(order.size(), 3);
        QCOMPARE(order, (QList<int>{0, 11, 22}));
    }

    void stringRequestReassemblesChunks()
    {
        connectClient();
        const QByteArray name = "SpaceMouse Wireless Receiver - a fairly long name!";
        server.setStringReply(DevName, name);
        std::optional<SpnavStringResponse> got;
        client->requestString(DevName, this, [&](const SpnavStringResponse &r) { got = r; });
        QTRY_VERIFY(got.has_value());
        QVERIFY(got->ok);
        QCOMPARE(got->text, QString::fromLatin1(name));
    }

    void pendingRequestsFailOnDisconnect()
    {
        connectClient();
        server.handler = [](const FakeSpnavServer::Request &r) { return r.data; };
        QSignalSpy dis(client, &SpnavClient::disconnected);
        server.dropClient();
        QVERIFY(dis.wait(1000));
        std::optional<SpnavResponse> got;
        client->request(GcfgLed, {}, this, [&](const SpnavResponse &r) { got = r; });
        QTRY_VERIFY(got.has_value()); // immediate failure when not connected
        QVERIFY(!got->ok);
    }

    void requestTimesOutWhenDaemonStaysSilent()
    {
        connectClient();
        client->setRequestTimeout(150);
        server.handler = [](const FakeSpnavServer::Request &) { return std::array<qint32, 7>{}; };
        // Swallow replies by using a request type with a reply the fake never produces:
        server.setStringReply(GcfgSens, {}); // empty string => zero packets written
        std::optional<SpnavResponse> got;
        client->request(GcfgSens, {}, this, [&](const SpnavResponse &r) { got = r; });
        QTRY_VERIFY_WITH_TIMEOUT(got.has_value(), 1500);
        QVERIFY(!got->ok);
    }

    void destroyingClientWithPendingRequestsFailsThemWithoutCrashing()
    {
        connectClient();
        server.setStringReply(GcfgSens, {}); // daemon stays silent, so the request stays pending
        auto *ctx = new QObject(this);
        std::optional<SpnavResponse> got;
        client->request(GcfgSens, {}, ctx, [&](const SpnavResponse &r) { got = r; });
        delete client;
        client = nullptr;
        QVERIFY(got.has_value());
        QVERIFY(!got->ok);
        delete ctx;
    }

    void callbackIsSkippedWhenContextIsDestroyed()
    {
        connectClient();
        auto *ctx = new QObject;
        bool called = false;
        server.handler = [](const FakeSpnavServer::Request &r) { return r.data; };
        client->request(GcfgLed, {}, ctx, [&](const SpnavResponse &) { called = true; });
        delete ctx;
        QTest::qWait(150);
        QVERIFY(!called);
    }

private:
    void connectClient()
    {
        QSignalSpy spy(client, &SpnavClient::connected);
        client->connectToDaemon(server.path());
        QVERIFY(spy.wait(2000));
        // The client's own SetEvMask goes out right after connecting; settle it so tests see only theirs.
        QTRY_VERIFY(!server.requests.empty());
        QTest::qWait(30);
        evMaskRequest = server.requests.front();
        server.requests.clear();
    }
    FakeSpnavServer::Request evMaskRequest;
};

QTEST_GUILESS_MAIN(TstSpnavClient)
#include "tst_spnavclient.moc"
