// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// The HTTPS + WebSocket front door, tested over real TLS on the loopback with the certificate the product generates.
#include "bridgecertificate.h"
#include "bridgeserver.h"
#include "viewmath.h"
#include "bridgetesthelpers.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QSignalSpy>
#include <QSslSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QWebSocket>
#include <QWebSocketHandshakeOptions>

using namespace ViewMath;

class TstBridgeServer : public QObject
{
    Q_OBJECT
    QTemporaryDir dir;
    std::optional<BridgeCertificate> cert;

    std::unique_ptr<BridgeServer> make(std::function<void(BridgeServerConfig &)> tweak = {})
    {
        BridgeServerConfig cfg;
        cfg.address = QHostAddress::LocalHost;
        cfg.port = 0;
        cfg.certificate = cert->certificate;
        cfg.key = cert->key;
        if (tweak) tweak(cfg);
        auto s = std::make_unique<BridgeServer>(cfg);
        QString err;
        if (!s->start(&err)) qWarning("start failed: %s", qPrintable(err));
        return s;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QString err;
        cert = BridgeCertificate::ensure(dir.filePath(QStringLiteral("c")), &err);
        QVERIFY2(cert, qPrintable(err));
    }

    // ---- listening ----
    void listensAndStops()
    {
        auto s = make();
        QVERIFY(s->listening());
        QVERIFY(s->port() != 0);
        const quint16 p = s->port();
        s->stop();
        QVERIFY(!s->listening());
        QTcpSocket probe;
        probe.connectToHost(QHostAddress::LocalHost, p);
        QTRY_VERIFY_WITH_TIMEOUT(probe.state() == QAbstractSocket::UnconnectedState, 1000);
        QCOMPARE(probe.error(), QAbstractSocket::ConnectionRefusedError);
    }

    void reportsAPortThatIsAlreadyTaken()
    {
        QTcpServer taken;
        QVERIFY(taken.listen(QHostAddress::LocalHost, 0));
        BridgeServerConfig cfg;
        cfg.address = QHostAddress::LocalHost;
        cfg.port = taken.serverPort();
        cfg.certificate = cert->certificate;
        cfg.key = cert->key;
        BridgeServer s(cfg);
        QString err;
        QVERIFY(!s.start(&err));
        QVERIFY(!err.isEmpty());
        QVERIFY(!s.listening());
    }

    void refusesToStartWithoutACertificate()
    {
        BridgeServerConfig cfg;
        cfg.address = QHostAddress::LocalHost;
        cfg.port = 0;
        BridgeServer s(cfg);
        QString err;
        QVERIFY(!s.start(&err));
        QVERIFY(!err.isEmpty());
    }

    // ---- the info endpoint 3Dconnexion clients fetch first ----
    void servesTheInfoEndpointToAllowedOrigins_data()
    {
        QTest::addColumn<QString>("origin");
        QTest::newRow("Onshape") << "https://cad.onshape.com";
        QTest::newRow("3Dconnexion") << "https://3dconnexion.com";
        QTest::newRow("DRIFT//LOCK") << "https://driftlock.online";
        QTest::newRow("the bridge itself") << "https://127.51.68.120:8181";
    }
    void servesTheInfoEndpointToAllowedOrigins()
    {
        QFETCH(QString, origin);
        auto s = make();
        const Response r = https(s->port(), get(QStringLiteral("/3dconnexion/nlproxy"), origin));
        QCOMPARE(r.status, 200);
        QCOMPARE(r.headers.value(QStringLiteral("access-control-allow-origin")), origin);
        QVERIFY(r.headers.value(QStringLiteral("vary")).contains(QStringLiteral("Origin"), Qt::CaseInsensitive));
        QVERIFY(r.headers.value(QStringLiteral("content-type")).startsWith(QStringLiteral("application/json")));
        const QJsonObject o = QJsonDocument::fromJson(r.body).object();
        QCOMPARE(o.value(QStringLiteral("port")).toInt(), int(s->port())); // where clients should connect next
        QVERIFY(!o.value(QStringLiteral("version")).toString().isEmpty());
    }

    void otherWebsitesCannotReadIt()
    {
        auto s = make();
        const Response r = https(s->port(), get(QStringLiteral("/3dconnexion/nlproxy"), QStringLiteral("https://evil.example")));
        QCOMPARE(r.status, 200); // harmless on its own...
        QVERIFY(!r.headers.contains(QStringLiteral("access-control-allow-origin"))); // ...but the browser will not hand it to the page
    }

    void anOriginMustMatchExactly()
    {
        auto s = make();
        for (const QString &o : {QStringLiteral("https://cad.onshape.com.evil.example"), QStringLiteral("http://cad.onshape.com"),
                                 QStringLiteral("https://CAD.ONSHAPE.COM.attacker.io"), QStringLiteral("null"), QStringLiteral("https://cad.onshape.com:444")}) {
            const Response r = https(s->port(), get(QStringLiteral("/3dconnexion/nlproxy"), o));
            QVERIFY2(!r.headers.contains(QStringLiteral("access-control-allow-origin")), qPrintable(o));
        }
    }

    void answersAPreflightIncludingChromesPrivateNetworkRequest()
    {
        auto s = make();
        const Response r = https(s->port(), get(QStringLiteral("/3dconnexion/nlproxy"), QStringLiteral("https://driftlock.online"), QStringLiteral("OPTIONS"),
                                                "Access-Control-Request-Method: GET\r\nAccess-Control-Request-Headers: x-custom\r\nAccess-Control-Request-Private-Network: true\r\n"));
        QVERIFY(r.status == 200 || r.status == 204);
        QCOMPARE(r.headers.value(QStringLiteral("access-control-allow-origin")), QStringLiteral("https://driftlock.online"));
        QVERIFY(r.headers.value(QStringLiteral("access-control-allow-methods")).contains(QStringLiteral("GET")));
        QCOMPARE(r.headers.value(QStringLiteral("access-control-allow-private-network")), QStringLiteral("true"));
        QVERIFY(r.headers.value(QStringLiteral("access-control-allow-headers")).contains(QStringLiteral("x-custom"), Qt::CaseInsensitive));
    }

    void aPreflightCannotSmuggleHeadersIntoTheAnswer()
    {
        auto s = make();
        const Response r = https(s->port(), get(QStringLiteral("/3dconnexion/nlproxy"), QStringLiteral("https://driftlock.online"), QStringLiteral("OPTIONS"),
                                                "Access-Control-Request-Method: GET\r\nAccess-Control-Request-Headers: x\rSet-Cookie: pwned=1\r\n"));
        QVERIFY(!r.headers.value(QStringLiteral("access-control-allow-headers")).contains(QLatin1Char('\r')));
        QVERIFY(!r.headers.contains(QStringLiteral("set-cookie")));
    }

    void aPreflightFromAStrangerGetsNoPermissions()
    {
        auto s = make();
        const Response r = https(s->port(), get(QStringLiteral("/3dconnexion/nlproxy"), QStringLiteral("https://evil.example"), QStringLiteral("OPTIONS"),
                                                "Access-Control-Request-Method: GET\r\nAccess-Control-Request-Private-Network: true\r\n"));
        QVERIFY(!r.headers.contains(QStringLiteral("access-control-allow-origin")));
        QVERIFY(!r.headers.contains(QStringLiteral("access-control-allow-private-network")));
    }

    void theBridgeRootPageAnswersSoTheCertificateCanBeAccepted()
    {
        // Users accept the self-signed certificate by opening https://127.51.68.120:8181 once.
        auto s = make();
        const Response r = https(s->port(), get(QStringLiteral("/")));
        QCOMPARE(r.status, 200);
        QVERIFY(r.headers.value(QStringLiteral("content-type")).startsWith(QStringLiteral("text/html")));
        QVERIFY(r.body.contains("KSpaceMouse"));
    }

    void unknownPathsAndMethodsAreRefused()
    {
        auto s = make();
        QCOMPARE(https(s->port(), get(QStringLiteral("/admin"))).status, 404);
        QCOMPARE(https(s->port(), get(QStringLiteral("/3dconnexion/nlproxy"), {}, QStringLiteral("POST"), "Content-Length: 0\r\n")).status, 405);
        QCOMPARE(https(s->port(), get(QStringLiteral("/3dconnexion/nlproxy"), {}, QStringLiteral("DELETE"))).status, 405);
    }

    void garbageGetsA400AndTheDoor()
    {
        auto s = make();
        const Response r = https(s->port(), "this is not http\r\n\r\n");
        QCOMPARE(r.status, 400);
        QVERIFY(r.closedByServer);
    }

    void anEndlessRequestIsCutOff()
    {
        auto s = make();
        const Response r = https(s->port(), QByteArray("GET / HTTP/1.1\r\nX-Pad: ") + QByteArray(40000, 'a'));
        QVERIFY(r.closedByServer);
        QVERIFY(r.status == 0 || r.status == 400 || r.status == 431);
    }

    void aStalledClientIsDropped()
    {
        auto s = make([](BridgeServerConfig &c) { c.requestTimeoutMs = 200; });
        const Response r = https(s->port(), "GET / HTTP/1.1\r\nHost: x\r\n", 1500); // never finishes its headers
        QVERIFY(r.closedByServer);
    }

    void aPlainTextClientOnTheTlsPortIsHarmless()
    {
        auto s = make();
        QTcpSocket plain;
        plain.connectToHost(QHostAddress::LocalHost, s->port());
        QTRY_VERIFY_WITH_TIMEOUT(plain.state() == QAbstractSocket::ConnectedState, 1000);
        plain.write("GET / HTTP/1.1\r\n\r\n");
        QTest::qWait(300);
        plain.disconnectFromHost();
        // and the server still works afterwards
        QCOMPARE(https(s->port(), get(QStringLiteral("/"))).status, 200);
    }

    // ---- WebSocket ----
    void speaksWampOverTheWebSocketAndGreetsFirst()
    {
        auto s = make();
        Browser b(QStringLiteral("https://driftlock.online"));
        b.handshake = false;
        b.open(s->port());
        QTRY_VERIFY_WITH_TIMEOUT(b.ws.state() == QAbstractSocket::ConnectedState, 3000);
        QCOMPARE(b.ws.subprotocol(), QStringLiteral("wamp")); // browsers refuse the connection otherwise
        QTRY_VERIFY_WITH_TIMEOUT(!b.received.isEmpty(), 2000);
        const QJsonArray w = QJsonDocument::fromJson(b.received.first().toUtf8()).array();
        QCOMPARE(w.at(0).toInt(), 0);
        QCOMPARE(w.at(2).toInt(), 1);
        QVERIFY(!w.at(3).toString().isEmpty());
    }

    void acceptsAClientThatAsksForNoSubprotocol()
    {
        auto s = make();
        Browser b(QStringLiteral("https://cad.onshape.com"));
        b.handshake = false;
        b.open(s->port(), false);
        QTRY_VERIFY_WITH_TIMEOUT(b.ws.state() == QAbstractSocket::ConnectedState, 3000);
    }

    void refusesWebSocketsFromOtherWebsites()
    {
        auto s = make();
        Browser b(QStringLiteral("https://evil.example"));
        b.handshake = false;
        QSignalSpy connected(&b.ws, &QWebSocket::connected);
        b.open(s->port());
        QTest::qWait(700);
        QCOMPARE(connected.count(), 0);
        QVERIFY(b.ws.state() != QAbstractSocket::ConnectedState);
        QCOMPARE(s->clientCount(), 0);
    }

    void aWebSocketHandshakeOnAnyOtherPathIsRefused()
    {
        auto s = make();
        const Response r = https(s->port(),
                                 "GET /private HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\n"
                                 "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Protocol: wamp\r\n\r\n");
        QCOMPARE(r.status, 404);
    }

    void runsTheWholeConversationAndMovesTheView()
    {
        auto s = make();
        Browser b(QStringLiteral("https://driftlock.online"));
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);

        const Motion m{0, 0, 0, 150, -90, 30};
        s->motion(m);
        QTRY_VERIFY_WITH_TIMEOUT(!b.lastWrite(QStringLiteral("view.affine")).isUndefined(), 3000);
        const Mat4 want = navigate(identity(), m, Extents{-1, -1, -1, 1, 1, 1});
        const auto got = matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(got);
        for (size_t i = 0; i < 16; ++i) QVERIFY(std::abs((*got)[i] - want[i]) < 1e-9);
    }

    void aStrangerNamedClientIsRefusedAndReported()
    {
        auto s = make();
        QSignalSpy refused(s.get(), &BridgeServer::clientRefused);
        Browser b(QStringLiteral("https://driftlock.online"));
        b.name = QStringLiteral("Some Other App");
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->clientCount(), 1, 3000);
        QTest::qWait(200);
        s->motion(Motion{0, 0, 0, 100, 0, 0});
        QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, 2000);
        QCOMPARE(b.reads, 0);
    }

    void theClientAllowListComesFromTheConfiguration()
    {
        auto s = make([](BridgeServerConfig &c) { c.allowedClients = {QStringLiteral("Some Other App")}; });
        Browser b(QStringLiteral("https://driftlock.online"));
        b.name = QStringLiteral("Some Other App");
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
    }

    void theOriginAllowListComesFromTheConfiguration()
    {
        auto s = make([](BridgeServerConfig &c) { c.allowedOrigins = {QStringLiteral("https://my.cad.example")}; });
        Browser ok(QStringLiteral("https://my.cad.example"));
        ok.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->clientCount(), 1, 3000);
        Browser no(QStringLiteral("https://driftlock.online"));
        no.handshake = false;
        no.open(s->port());
        QTest::qWait(600);
        QCOMPARE(s->clientCount(), 1);
    }

    void everyConnectedBrowserMovesTogetherAndLeavingIsTracked()
    {
        auto s = make();
        Browser a(QStringLiteral("https://driftlock.online")), b(QStringLiteral("https://cad.onshape.com"));
        b.name = QStringLiteral("Onshape");
        a.open(s->port());
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 2, 3000);
        s->motion(Motion{0, 0, 0, 100, 0, 0});
        QTRY_VERIFY_WITH_TIMEOUT(!a.lastWrite(QStringLiteral("view.affine")).isUndefined() && !b.lastWrite(QStringLiteral("view.affine")).isUndefined(), 3000);
        a.ws.close();
        QTRY_COMPARE_WITH_TIMEOUT(s->clientCount(), 1, 3000);
        s->motion(Motion{0, 0, 0, 100, 0, 0}); // must not touch the departed one
        QTRY_VERIFY_WITH_TIMEOUT(b.writes.size() > 2, 3000);
    }

    void removingASiteDisconnectsItsPagesAtOnce()
    {
        auto s = make();
        Browser a(QStringLiteral("https://driftlock.online")), b(QStringLiteral("https://cad.onshape.com"));
        b.name = QStringLiteral("Onshape");
        a.open(s->port());
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 2, 3000);
        s->setAllowedOrigins({QStringLiteral("https://cad.onshape.com")});
        QTRY_VERIFY_WITH_TIMEOUT(a.ws.state() == QAbstractSocket::UnconnectedState, 3000);
        QTRY_COMPARE_WITH_TIMEOUT(s->clientCount(), 1, 3000);
        QCOMPARE(b.ws.state(), QAbstractSocket::ConnectedState);
    }

    void changingTheAppNamesAppliesToPagesAlreadyConnected()
    {
        auto s = make();
        Browser a(QStringLiteral("https://driftlock.online"));
        a.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        QCOMPARE(s->clientNames(), QStringList{QStringLiteral("DRIFT//LOCK")});
        s->setAllowedClients({QStringLiteral("Onshape")});
        QCOMPARE(s->activeClientCount(), 0);
        QCOMPARE(s->clientCount(), 1); // still connected, just not driven
        s->setAllowedClients({QStringLiteral("DRIFT//LOCK")});
        QCOMPARE(s->activeClientCount(), 1);
    }

    void aPageThatNeverAnswersWritesStillFollowsThePuckSmoothly()
    {
        auto s = make();
        Browser b(QStringLiteral("https://driftlock.online"));
        b.ackWrites = false;
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 1000) {
            s->motion(Motion{0, 0, 0, 100, 0, 0});
            QTest::qWait(4);
        }
        int affineWrites = 0;
        for (const auto &w : b.writes) affineWrites += w.first == QStringLiteral("view.affine");
        QVERIFY2(affineWrites >= 30, qPrintable(QStringLiteral("only %1 updates in a second").arg(affineWrites)));
    }

    void theResponseReachesPagesConnectedBeforeAndAfter()
    {
        auto s = make([](BridgeServerConfig &c) { c.response = InputResponse{50, 1}; });
        Browser a(QStringLiteral("https://driftlock.online"));
        a.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        s->motion(Motion{30, 0, 0, 0, 0, 0}); // inside the dead zone: the view stays where it is
        QTRY_VERIFY_WITH_TIMEOUT(!a.lastWrite(QStringLiteral("view.affine")).isUndefined(), 3000);
        QVERIFY(std::abs((*matFromJson(a.lastWrite(QStringLiteral("view.affine"))))[12]) < 1e-12);

        s->setResponse(InputResponse{}); // already connected: takes effect at once
        s->motion(Motion{0, 0, 0, 0, 0, 0});
        QTest::qWait(450);
        a.writes.clear();
        s->motion(Motion{30, 0, 0, 0, 0, 0});
        QTRY_VERIFY_WITH_TIMEOUT(!a.lastWrite(QStringLiteral("view.affine")).isUndefined(), 3000);
        QVERIFY(std::abs((*matFromJson(a.lastWrite(QStringLiteral("view.affine"))))[12]) > 1e-6);

        s->setResponse(InputResponse{50, 1});
        Browser late(QStringLiteral("https://driftlock.online")); // a page that arrives afterwards gets the current setting
        late.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 2, 3000);
        s->motion(Motion{0, 0, 0, 0, 0, 0});
        QTest::qWait(450);
        s->motion(Motion{30, 0, 0, 0, 0, 0});
        QTRY_VERIFY_WITH_TIMEOUT(!late.lastWrite(QStringLiteral("view.affine")).isUndefined(), 3000);
        QVERIFY(std::abs((*matFromJson(late.lastWrite(QStringLiteral("view.affine"))))[12]) < 1e-12);
    }

    void theFeelSettingsReachPagesConnectedBeforeAndAfter()
    {
        auto s = make([](BridgeServerConfig &c) { c.feel = Feel{2.0, 1.0, 1.0}; });
        Browser a(QStringLiteral("https://driftlock.online"));
        a.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        s->motion(Motion{100, 0, 0, 0, 0, 0});
        QTRY_VERIFY_WITH_TIMEOUT(!a.lastWrite(QStringLiteral("view.affine")).isUndefined(), 3000);
        const double doubled = std::abs((*matFromJson(a.lastWrite(QStringLiteral("view.affine"))))[12]);

        s->setFeel(Feel{4.0, 1.0, 1.0}); // already connected: takes effect at once
        a.writes.clear();
        a.props[QStringLiteral("view.affine")] = matToJson(identity());
        s->motion(Motion{0, 0, 0, 0, 0, 0}); // let go, so the next push is a fresh gesture
        QTest::qWait(450);                   // longer than the pause that keeps a gesture going
        a.writes.clear();
        s->motion(Motion{100, 0, 0, 0, 0, 0});
        QTRY_VERIFY_WITH_TIMEOUT(!a.lastWrite(QStringLiteral("view.affine")).isUndefined(), 3000);
        const double quadrupled = std::abs((*matFromJson(a.lastWrite(QStringLiteral("view.affine"))))[12]);
        QVERIFY2(std::abs(quadrupled / doubled - 2.0) < 1e-6, qPrintable(QStringLiteral("%1 / %2").arg(quadrupled).arg(doubled)));

        Browser late(QStringLiteral("https://driftlock.online")); // a page that arrives afterwards gets the current setting
        late.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 2, 3000);
        s->motion(Motion{0, 0, 0, 0, 0, 0});
        QTest::qWait(450);
        s->motion(Motion{100, 0, 0, 0, 0, 0});
        QTRY_VERIFY_WITH_TIMEOUT(!late.lastWrite(QStringLiteral("view.affine")).isUndefined(), 3000);
        QVERIFY(std::abs(std::abs((*matFromJson(late.lastWrite(QStringLiteral("view.affine"))))[12]) - quadrupled) < 1e-9);
    }

    void aBoundButtonRunsTheCommandOfPagesConnectedBeforeAndAfter()
    {
        auto s = make();
        Browser early(QStringLiteral("https://cad.onshape.com"));
        early.name = QStringLiteral("Onshape");
        early.commands = sampleCommands();
        early.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        ButtonBindings bb;
        bb.set(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0, CommandRef{QStringLiteral("Part Studio"), QStringLiteral("extrude")});
        QTRY_VERIFY_WITH_TIMEOUT(!s->commandTrees().isEmpty(), 3000);
        s->setButtonBindings(bb);
        s->button(0, true);
        QTRY_VERIFY_WITH_TIMEOUT(!early.lastWrite(QStringLiteral("commands.activeCommand")).isUndefined(), 3000);
        QCOMPARE(early.lastWrite(QStringLiteral("commands.activeCommand")), QJsonValue(QStringLiteral("Part Studio-extrude")));

        Browser late(QStringLiteral("https://cad.onshape.com")); // arrives after the bindings were set
        late.name = QStringLiteral("Onshape");
        late.commands = sampleCommands();
        late.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 2, 3000);
        QTest::qWait(100);
        s->button(0, true);
        QTRY_VERIFY_WITH_TIMEOUT(!late.lastWrite(QStringLiteral("commands.activeCommand")).isUndefined(), 3000);
    }

    void theServerReportsEachApplicationsCommandsAsTheyChange()
    {
        auto s = make();
        QSignalSpy spy(s.get(), &BridgeServer::commandsChanged);
        Browser b(QStringLiteral("https://cad.onshape.com"));
        b.name = QStringLiteral("Onshape");
        b.commands = sampleCommands();
        b.open(s->port());
        QTRY_VERIFY_WITH_TIMEOUT(spy.count() >= 1, 3000);
        QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("Onshape"));
        const QJsonObject tree = spy.at(0).at(1).toJsonObject();
        QCOMPARE(tree.value(QStringLiteral("categories")).toArray().size(), 2);
        QCOMPARE(s->commandTrees().value(QStringLiteral("Onshape")).toObject().value(QStringLiteral("activeSet")).toString(), QStringLiteral("Part Studio"));
        b.ws.close();
        QTRY_COMPARE_WITH_TIMEOUT(s->clientCount(), 0, 3000);
        QVERIFY(s->commandTrees().isEmpty()); // only what is connected right now
    }

    void aPageWithoutCommandsIsNotListedAsHavingAny()
    {
        auto s = make();
        Browser b(QStringLiteral("https://cad.onshape.com"));
        b.name = QStringLiteral("Onshape");
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        QVERIFY(s->commandTrees().isEmpty());
    }

    void aButtonReachesTheBrowser()
    {
        auto s = make();
        Browser b(QStringLiteral("https://driftlock.online"));
        b.props[QStringLiteral("views.front")] = QJsonArray{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 7, 8, 9, 1};
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        s->button(0, true);
        QTRY_VERIFY_WITH_TIMEOUT(!b.lastWrite(QStringLiteral("view.extents")).isUndefined(), 3000);
        QCOMPARE(b.lastWrite(QStringLiteral("view.affine")), b.props.value(QStringLiteral("views.front")));
    }

    void tooManyConnectionsAreTurnedAway()
    {
        auto s = make([](BridgeServerConfig &c) { c.maxConnections = 2; });
        Browser a(QStringLiteral("https://driftlock.online")), b(QStringLiteral("https://driftlock.online")), c(QStringLiteral("https://driftlock.online"));
        a.open(s->port());
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->clientCount(), 2, 3000);
        c.handshake = false;
        c.open(s->port());
        QTRY_VERIFY_WITH_TIMEOUT(c.ws.state() == QAbstractSocket::UnconnectedState, 3000);
        QCOMPARE(s->clientCount(), 2);
    }

    void stoppingTheServerDisconnectsEveryone()
    {
        auto s = make();
        Browser a(QStringLiteral("https://driftlock.online"));
        a.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->clientCount(), 1, 3000);
        s->stop();
        QTRY_VERIFY_WITH_TIMEOUT(a.ws.state() == QAbstractSocket::UnconnectedState, 3000);
        QCOMPARE(s->clientCount(), 0);
    }

    void aHugeMessageDropsTheConnectionNotTheServer()
    {
        auto s = make();
        Browser a(QStringLiteral("https://driftlock.online"));
        a.handshake = false;
        a.open(s->port());
        QTRY_VERIFY_WITH_TIMEOUT(a.ws.state() == QAbstractSocket::ConnectedState, 3000);
        a.ws.sendTextMessage(QString(8 * 1024 * 1024, QLatin1Char('x')));
        QTRY_VERIFY_WITH_TIMEOUT(a.ws.state() == QAbstractSocket::UnconnectedState, 5000);
        QCOMPARE(https(s->port(), get(QStringLiteral("/"))).status, 200);
    }
};

QTEST_GUILESS_MAIN(TstBridgeServer)
#include "tst_bridgeserver.moc"
