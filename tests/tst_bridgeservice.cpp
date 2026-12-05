// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// The daemon's side of the bridge: off by default, remembered across restarts, fed by the real puck.
#include "bridgecontroller.h"
#include "bridgeservice.h"
#include "bridgetesthelpers.h"
#include "daemoncore.h"
#include "profileengine.h"

#include <QJsonDocument>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>

static QStringList sl(std::initializer_list<const char *> items)
{
    QStringList out;
    for (const char *i : items) out << QString::fromLatin1(i);
    return out;
}

class TstBridgeService : public QObject
{
    Q_OBJECT
    QTemporaryDir dir;
    QString settings, certs;
    std::unique_ptr<DaemonCore> core;

    std::unique_ptr<BridgeService> make(quint16 port = 0)
    {
        auto s = std::make_unique<BridgeService>(core.get());
        s->setSettingsPath(settings);
        s->setCertificateDir(certs);
        s->setListenAddress(QHostAddress::LocalHost, port);
        s->setRetryInterval(60);
        return s;
    }
    static QByteArray slurp(const QString &p)
    {
        QFile f(p);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }

private Q_SLOTS:
    void init()
    {
        QDir(dir.path()).removeRecursively();
        QDir().mkpath(dir.path());
        settings = dir.filePath(QStringLiteral("bridge.json"));
        certs = dir.filePath(QStringLiteral("certs"));
        core = std::make_unique<DaemonCore>();
    }

    // ---- off by default, and quiet about it ----
    void startsOffAndTouchesNothing()
    {
        auto s = make();
        s->load();
        QVERIFY(!s->enabled());
        QCOMPARE(s->state(), BridgeService::State::Off);
        QCOMPARE(s->stateName(), QStringLiteral("off"));
        QVERIFY(!QFile::exists(settings));
        QVERIFY(!QFile::exists(certs));
        QCOMPARE(s->clientCount(), 0);
        QCOMPARE(s->allowedOrigins(), BridgeService::defaultOrigins());
        QCOMPARE(s->allowedClients(), BridgeService::defaultClients());
    }

    void enablingStartsTheServerAndRemembersIt()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        QCOMPARE(s->state(), BridgeService::State::Listening);
        QVERIFY(s->enabled());
        QVERIFY(QFile::exists(certs + QStringLiteral("/cert.pem")));
        QVERIFY(s->url().startsWith(QStringLiteral("https://127.0.0.1:")));
        QCOMPARE(https(s->port(), get(QStringLiteral("/"))).status, 200);
        QVERIFY(slurp(settings).contains("\"enabled\": true") || slurp(settings).contains("\"enabled\":true"));

        // a new daemon run picks it up by itself
        s.reset();
        auto again = make();
        again->load();
        QCOMPARE(again->state(), BridgeService::State::Listening);
    }

    void disablingStopsItAndRemembersThat()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        const quint16 p = s->port();
        s->setEnabled(false);
        QCOMPARE(s->state(), BridgeService::State::Off);
        QCOMPARE(https(p, get(QStringLiteral("/")), 500).status, 0); // nobody home
        auto again = make();
        again->load();
        QVERIFY(!again->enabled());
        QCOMPARE(again->state(), BridgeService::State::Off);
    }

    void enablingTwiceIsHarmless()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        const quint16 p = s->port();
        s->setEnabled(true);
        QCOMPARE(s->port(), p);
        s->setEnabled(false);
        s->setEnabled(false);
        QCOMPARE(s->state(), BridgeService::State::Off);
    }

    // ---- settings file ----
    void aDamagedSettingsFileMeansDefaultsAndIsLeftAlone()
    {
        QFile f(settings);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{ this is not json");
        f.close();
        auto s = make();
        s->load();
        QVERIFY(!s->enabled());
        QCOMPARE(s->allowedOrigins(), BridgeService::defaultOrigins());
        QCOMPARE(slurp(settings), QByteArray("{ this is not json")); // the user can still fix it by hand
        s->setEnabled(true); // a deliberate change replaces it with a good file
        QVERIFY(QJsonDocument::fromJson(slurp(settings)).isObject());
    }

    void wrongTypesFallBackKeyByKey()
    {
        QFile f(settings);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"enabled\":\"yes\",\"allowedOrigins\":\"nope\",\"allowedClients\":[\"My CAD\",5,\"\"]}");
        f.close();
        auto s = make();
        s->load();
        QVERIFY(!s->enabled());
        QCOMPARE(s->allowedOrigins(), BridgeService::defaultOrigins());
        QCOMPARE(s->allowedClients(), QStringList{QStringLiteral("My CAD")});
    }

    void listsSurviveARestart()
    {
        auto s = make();
        s->load();
        s->setAllowedOrigins({QStringLiteral("https://my.cad.example")});
        s->setAllowedClients({QStringLiteral("My CAD")});
        s.reset();
        auto again = make();
        again->load();
        QCOMPARE(again->allowedOrigins(), QStringList{QStringLiteral("https://my.cad.example")});
        QCOMPARE(again->allowedClients(), QStringList{QStringLiteral("My CAD")});
    }

    void aSettingsFileThatCannotBeWrittenDoesNotStopTheBridge()
    {
        auto s = make();
        s->setSettingsPath(QStringLiteral("/proc/nope/bridge.json"));
        s->load();
        s->setEnabled(true);
        QCOMPARE(s->state(), BridgeService::State::Listening);
    }

    // ---- things going wrong ----
    void aBusyPortFailsWithAReasonAndIsRetried()
    {
        QTcpServer holder;
        QVERIFY(holder.listen(QHostAddress::LocalHost, 0));
        auto s = make(holder.serverPort());
        s->load();
        s->setEnabled(true);
        QCOMPARE(s->state(), BridgeService::State::Failed);
        QVERIFY(!s->error().isEmpty());
        QVERIFY(s->enabled()); // still what the user asked for
        QCOMPARE(s->stateName(), QStringLiteral("failed"));
        holder.close();
        QTRY_COMPARE_WITH_TIMEOUT(s->state(), BridgeService::State::Listening, 2000);
        QVERIFY(s->error().isEmpty());
    }

    void turningItOffStopsTheRetrying()
    {
        QTcpServer holder;
        QVERIFY(holder.listen(QHostAddress::LocalHost, 0));
        auto s = make(holder.serverPort());
        s->load();
        s->setEnabled(true);
        s->setEnabled(false);
        holder.close();
        QTest::qWait(300);
        QCOMPARE(s->state(), BridgeService::State::Off);
    }

    void missingOpensslIsReportedNotFatal()
    {
        qputenv("KSPACEMOUSE_OPENSSL", "/nonexistent/openssl");
        auto s = make();
        s->load();
        s->setEnabled(true);
        qunsetenv("KSPACEMOUSE_OPENSSL");
        QCOMPARE(s->state(), BridgeService::State::Failed);
        QVERIFY(s->error().contains(QStringLiteral("openssl")));
    }

    // ---- status changes are announced ----
    void announcesEveryChangeThatTheUiShows()
    {
        auto s = make();
        s->load();
        QSignalSpy changed(s.get(), &BridgeService::changed);
        s->setEnabled(true);
        QVERIFY(changed.count() >= 1);
        changed.clear();
        Browser b(QStringLiteral("https://driftlock.online"));
        b.open(s->port());
        QTRY_VERIFY_WITH_TIMEOUT(changed.count() >= 1, 3000);
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        QCOMPARE(s->clientCount(), 1);
        QCOMPARE(s->clientNames(), QStringList{QStringLiteral("DRIFT//LOCK")});
        changed.clear();
        b.ws.close();
        QTRY_VERIFY_WITH_TIMEOUT(changed.count() >= 1, 3000);
        QCOMPARE(s->clientCount(), 0);
        QVERIFY(s->clientNames().isEmpty());
    }

    // ---- the puck ----
    void theDevicesMotionMovesThePage()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        Browser b(QStringLiteral("https://driftlock.online"));
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);

        Q_EMIT core->motion(10, 20, 30, 40, 50, 60, 16);
        QTRY_VERIFY_WITH_TIMEOUT(!b.lastWrite(QStringLiteral("view.affine")).isUndefined(), 3000);
        const Mat4 want = navigate(identity(), BridgeController::fromDevice(10, 20, 30, 40, 50, 60), Extents{-1, -1, -1, 1, 1, 1});
        const auto got = matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(got);
        for (size_t i = 0; i < 16; ++i) QVERIFY(std::abs((*got)[i] - want[i]) < 1e-9);
    }

    void theDevicesButtonResetsThePage()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        Browser b(QStringLiteral("https://driftlock.online"));
        b.props[QStringLiteral("views.front")] = QJsonArray{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 3, 2, 1, 1};
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        Q_EMIT core->button(0, true);
        QTRY_VERIFY_WITH_TIMEOUT(!b.lastWrite(QStringLiteral("view.extents")).isUndefined(), 3000);
        QCOMPARE(b.lastWrite(QStringLiteral("view.affine")), b.props.value(QStringLiteral("views.front")));
    }

    void inputWhileOffGoesNowhereAndHurtsNothing()
    {
        auto s = make();
        s->load();
        Q_EMIT core->motion(1, 2, 3, 4, 5, 6, 16);
        Q_EMIT core->button(0, true);
        QCOMPARE(s->state(), BridgeService::State::Off);
    }

    // ---- who may connect ----
    void origins_data()
    {
        QTest::addColumn<QStringList>("given");
        QTest::addColumn<QStringList>("kept");
        QTest::newRow("good ones stay") << sl({"https://a.example", "https://b.example:8443"}) << sl({"https://a.example", "https://b.example:8443"});
        QTest::newRow("wildcards are not allowed") << sl({"*", "https://*.example", "https://*"}) << sl({});
        QTest::newRow("only https") << sl({"http://a.example", "ftp://a.example", "a.example"}) << sl({});
        QTest::newRow("no paths, queries, users") << sl({"https://a.example/path", "https://a.example?x=1", "https://u@a.example", "https://a.example/"}) << sl({});
        QTest::newRow("whitespace trimmed, case folded") << sl({"  https://A.Example  "}) << sl({"https://a.example"});
        QTest::newRow("duplicates removed, order kept") << sl({"https://b.example", "https://a.example", "https://b.example"}) << sl({"https://b.example", "https://a.example"});
        QTest::newRow("empty entries dropped") << sl({"", "   "}) << sl({});
        QTest::newRow("bad ports") << sl({"https://a.example:0", "https://a.example:99999", "https://a.example:x", "https://a.example:"}) << sl({});
        QTest::newRow("no host") << sl({"https://", "https://:443"}) << sl({});
        QTest::newRow("spaces inside") << sl({"https://a b.example"}) << sl({});
    }
    void origins()
    {
        QFETCH(QStringList, given);
        QFETCH(QStringList, kept);
        auto s = make();
        s->load();
        s->setAllowedOrigins(given);
        QCOMPARE(s->allowedOrigins(), kept);
    }

    void thereIsALimitOnHowManyEntriesAreKept()
    {
        QStringList many;
        for (int i = 0; i < 100; ++i) many << QStringLiteral("https://site%1.example").arg(i);
        QCOMPARE(BridgeService::sanitizeOrigins(many).size(), 32);
        QStringList names;
        for (int i = 0; i < 100; ++i) names << QStringLiteral("App %1").arg(i);
        QCOMPARE(BridgeService::sanitizeClients(names).size(), 32);
        QCOMPARE(BridgeService::sanitizeClients({QString(500, QLatin1Char('x'))}).size(), 0);
    }

    void clientNamesAreTrimmedAndKeepTheirCase()
    {
        QCOMPARE(BridgeService::sanitizeClients({QStringLiteral("  Onshape "), QStringLiteral("onshape"), QStringLiteral("Onshape"), QString(), QStringLiteral("DRIFT//LOCK")}),
                 (QStringList{QStringLiteral("Onshape"), QStringLiteral("onshape"), QStringLiteral("DRIFT//LOCK")}));
    }

    void changingTheSitesDisconnectsThosePagesAndRefusesNewOnes()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        Browser b(QStringLiteral("https://driftlock.online"));
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->clientCount(), 1, 3000);
        s->setAllowedOrigins({QStringLiteral("https://cad.onshape.com")});
        QCOMPARE(s->state(), BridgeService::State::Listening); // still serving, for the others
        QTRY_COMPARE_WITH_TIMEOUT(s->clientCount(), 0, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(b.ws.state() == QAbstractSocket::UnconnectedState, 3000);
        Browser again(QStringLiteral("https://driftlock.online"));
        again.handshake = false;
        again.open(s->port());
        QTest::qWait(500);
        QCOMPARE(s->clientCount(), 0);
        Browser ok(QStringLiteral("https://cad.onshape.com"));
        ok.name = QStringLiteral("Onshape");
        ok.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
    }

    void changingTheAppNamesTakesEffectForNewConnections()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        s->setAllowedClients({QStringLiteral("My CAD")});
        Browser b(QStringLiteral("https://driftlock.online"));
        b.name = QStringLiteral("My CAD");
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
    }

    void resettingBringsBackTheDefaults()
    {
        auto s = make();
        s->load();
        s->setAllowedOrigins({QStringLiteral("https://x.example")});
        s->setAllowedClients({QStringLiteral("X")});
        s->resetAllowed();
        QCOMPARE(s->allowedOrigins(), BridgeService::defaultOrigins());
        QCOMPARE(s->allowedClients(), BridgeService::defaultClients());
    }

    // ---- how fast the view moves ----
    void theFeelStartsAtOneAndIsRememberedAndLimited()
    {
        auto s = make();
        s->load();
        QCOMPARE(s->feel().pan, 1.0);
        QCOMPARE(s->feel().turn, 1.0);
        QCOMPARE(s->feel().zoom, 1.0);
        s->setFeel(Feel{0.5, 2.0, 1.5});
        s.reset();
        auto again = make();
        again->load();
        QCOMPARE(again->feel().pan, 0.5);
        QCOMPARE(again->feel().turn, 2.0);
        QCOMPARE(again->feel().zoom, 1.5);
        again->setFeel(Feel{0.0, 100.0, -3.0}); // nonsense is pulled back into range
        QCOMPARE(again->feel().pan, BridgeService::minFeel());
        QCOMPARE(again->feel().turn, BridgeService::maxFeel());
        QCOMPARE(again->feel().zoom, BridgeService::minFeel());
        again->setFeel(Feel{std::nan(""), 1.0, 1.0});
        QCOMPARE(again->feel().pan, 1.0); // not-a-number means "as designed"
    }

    // ---- the dead zone and curve ----
    void theResponseStartsAsNoneAndIsRememberedAndLimited()
    {
        auto s = make();
        s->load();
        QCOMPARE(s->baseResponse().deadZone, 0.0);
        QCOMPARE(s->baseResponse().curve, 1.0);
        s->setBaseResponse(InputResponse{12, 1.7});
        s.reset();
        auto again = make();
        again->load();
        QCOMPARE(again->baseResponse().deadZone, 12.0);
        QCOMPARE(again->baseResponse().curve, 1.7);
        again->setBaseResponse(InputResponse{9999, 99});
        QCOMPARE(again->baseResponse().deadZone, ViewMath::maxDeadZone());
        QCOMPARE(again->baseResponse().curve, ViewMath::maxCurve());
        again->setBaseResponse(InputResponse{std::nan(""), -4});
        QCOMPARE(again->baseResponse().deadZone, 0.0);
        QCOMPARE(again->baseResponse().curve, ViewMath::minCurve());
    }

    void aDamagedResponseInTheFileFallsBackToNone()
    {
        QFile f(settings);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"response\":{\"deadZone\":\"big\",\"curve\":null}}");
        f.close();
        auto s = make();
        s->load();
        QCOMPARE(s->baseResponse().deadZone, 0.0);
        QCOMPARE(s->baseResponse().curve, 1.0);
    }

    void aProfilesOverrideWinsWhileItIsSetAndIsNeverSaved()
    {
        auto s = make();
        s->load();
        s->setBaseResponse(InputResponse{5, 1.2});
        QCOMPARE(s->response().curve, 1.2); // nothing overridden: the base applies
        s->setResponseOverride(20.0, 1.7);
        QCOMPARE(s->response().deadZone, 20.0);
        QCOMPARE(s->response().curve, 1.7);
        QCOMPARE(s->baseResponse().curve, 1.2); // the slider's value does not move
        s.reset();
        auto again = make();
        again->load();
        QCOMPARE(again->response().curve, 1.2); // the override was not written to disk
        again->setResponseOverride(20.0, 1.7);
        again->setResponseOverride(std::nullopt, std::nullopt);
        QCOMPARE(again->response().curve, 1.2);
        QCOMPARE(again->response().deadZone, 5.0);
    }

    void aProfileMayOverrideOnlyOneOfTheTwo()
    {
        auto s = make();
        s->load();
        s->setBaseResponse(InputResponse{5, 1.2});
        s->setResponseOverride(std::nullopt, 2.0);
        QCOMPARE(s->response().deadZone, 5.0); // from the base
        QCOMPARE(s->response().curve, 2.0);
        s->setBaseResponse(InputResponse{8, 1.2}); // the base moves under an override: the other half follows it
        QCOMPARE(s->response().deadZone, 8.0);
        QCOMPARE(s->response().curve, 2.0);
        s->setResponseOverride(30.0, std::nullopt);
        QCOMPARE(s->response().deadZone, 30.0);
        QCOMPARE(s->response().curve, 1.2);
        s->setResponseOverride(9999.0, -1.0); // limited like everything else
        QCOMPARE(s->response().deadZone, ViewMath::maxDeadZone());
        QCOMPARE(s->response().curve, ViewMath::minCurve());
    }

    void theActiveProfileDecidesTheResponse()
    {
        auto s = make();
        s->load();
        s->setBaseResponse(InputResponse{5, 1.2});
        Profile p;
        p.id = QStringLiteral("a");
        p.bridge.curve = 1.7;
        s->setActiveProfile(&p);
        QCOMPARE(s->response().curve, 1.7);
        QCOMPARE(s->response().deadZone, 5.0);
        p.bridge.deadZone = 12.0;
        s->setActiveProfile(&p);
        QCOMPARE(s->response().deadZone, 12.0);
        s->setActiveProfile(nullptr); // no profile matches: back to the saved setting
        QCOMPARE(s->response().curve, 1.2);
        QCOMPARE(s->response().deadZone, 5.0);
    }

    void followingTheEngineAppliesTheFocusedProfilesResponseAndSavedEditsToo()
    {
        auto s = make();
        s->load();
        s->setBaseResponse(InputResponse{5, 1.2});
        ProfileEngine engine;
        engine.setStorePath(dir.filePath(QStringLiteral("profiles.json")));
        s->followProfiles(&engine);
        Profile p;
        p.id = QStringLiteral("cad");
        p.name = QStringLiteral("CAD");
        p.appIds = {QStringLiteral("org.example.cad")};
        p.bridge.curve = 1.8;
        QVERIFY(engine.setProfiles(ProfileSet{{p}, {}}));
        QCOMPARE(s->response().curve, 1.2); // nothing focused yet
        WindowInfo w;
        w.appId = QStringLiteral("org.example.cad");
        engine.setActiveWindow(w);
        QCOMPARE(s->response().curve, 1.8);
        p.bridge.curve = 2.4; // edited and saved while it is focused: no change of profile, but it applies
        QVERIFY(engine.setProfiles(ProfileSet{{p}, {}}));
        QCOMPARE(s->response().curve, 2.4);
        engine.setActiveWindow(WindowInfo{QStringLiteral("other"), QStringLiteral("other"), QString()});
        QCOMPARE(s->response().curve, 1.2);
    }

    void aDamagedFeelInTheFileFallsBackToOne()
    {
        QFile f(settings);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"feel\":{\"pan\":\"fast\",\"turn\":3,\"zoom\":null}}");
        f.close();
        auto s = make();
        s->load();
        QCOMPARE(s->feel().pan, 1.0);
        QCOMPARE(s->feel().turn, 3.0);
        QCOMPARE(s->feel().zoom, 1.0);
    }

    void theFeelChangesTheStepOfAConnectedPage()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        Browser b(QStringLiteral("https://driftlock.online"));
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        Q_EMIT core->motion(0, 100, 0, 0, 0, 0, 16); // lift: the page's "z", which moves the view's vertical translation
        QTRY_VERIFY_WITH_TIMEOUT(!b.lastWrite(QStringLiteral("view.affine")).isUndefined(), 3000);
        const double normal = std::abs((*matFromJson(b.lastWrite(QStringLiteral("view.affine"))))[13]);
        QVERIFY(normal > 0);
        Q_EMIT core->motion(0, 0, 0, 0, 0, 0, 16);
        QTest::qWait(450); // the gesture only ends once the puck has rested a little
        s->setFeel(Feel{3.0, 1.0, 1.0});
        b.props[QStringLiteral("view.affine")] = matToJson(identity());
        Q_EMIT core->motion(0, 100, 0, 0, 0, 0, 16);
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(std::abs((*matFromJson(b.lastWrite(QStringLiteral("view.affine"))))[13]) - normal * 3.0) < 1e-9, 3000);
    }

    void aSavedFeelIsInEffectWhenTheServerStartsLater()
    {
        auto first = make();
        first->load();
        first->setFeel(Feel{3.0, 1.0, 1.0}); // set while the bridge is off
        first.reset();
        auto s = make();
        s->load();
        s->setEnabled(true);
        Browser b(QStringLiteral("https://driftlock.online"));
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        Q_EMIT core->motion(0, 100, 0, 0, 0, 0, 16);
        QTRY_VERIFY_WITH_TIMEOUT(!b.lastWrite(QStringLiteral("view.affine")).isUndefined(), 3000);
        QVERIFY(std::abs(std::abs((*matFromJson(b.lastWrite(QStringLiteral("view.affine"))))[13]) - 0.15) < 1e-9); // 100 * 0.0005 * 3
    }

    void theResponseChangesTheStepOfAConnectedPageWhetherSetByTheUserOrAProfile()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        Browser b(QStringLiteral("https://driftlock.online"));
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        auto push = [&](double want) {
            Q_EMIT core->motion(0, 0, 0, 0, 0, 0, 16);
            QTest::qWait(450); // the gesture only ends once the puck has rested a little
            b.props[QStringLiteral("view.affine")] = matToJson(identity());
            b.writes.clear();
            Q_EMIT core->motion(0, 100, 0, 0, 0, 0, 16);
            QTRY_VERIFY_WITH_TIMEOUT(!b.lastWrite(QStringLiteral("view.affine")).isUndefined(), 3000);
            const double got = std::abs((*matFromJson(b.lastWrite(QStringLiteral("view.affine"))))[13]);
            QVERIFY2(std::abs(got - want) < 1e-9, qPrintable(QStringLiteral("got %1, want %2").arg(got).arg(want)));
        };
        push(0.05);                                   // 100 * 0.0005, as designed
        s->setBaseResponse(InputResponse{50, 1});     // already connected: takes effect at once
        push(0.025);                                  // (100 - 50) * 0.0005
        s->setResponseOverride(80.0, std::nullopt);   // the focused profile asks for more
        push(0.01);
        s->setResponseOverride(std::nullopt, std::nullopt);
        push(0.025);
        s->setBaseResponse(InputResponse{});
        push(0.05);
    }

    void aSavedResponseIsInEffectWhenTheServerStartsLater()
    {
        auto s = make();
        s->load();
        s->setBaseResponse(InputResponse{50, 1}); // set while the bridge is off
        s->setResponseOverride(80.0, std::nullopt);
        s->setEnabled(true);
        Browser b(QStringLiteral("https://driftlock.online"));
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        Q_EMIT core->motion(0, 100, 0, 0, 0, 0, 16);
        QTRY_VERIFY_WITH_TIMEOUT(!b.lastWrite(QStringLiteral("view.affine")).isUndefined(), 3000);
        QVERIFY(std::abs(std::abs((*matFromJson(b.lastWrite(QStringLiteral("view.affine"))))[13]) - 0.01) < 1e-9); // (100 - 80) * 0.0005
    }

    // ---- buttons that run the page's commands ----
    void bindingsAreRememberedAndValidated()
    {
        auto s = make();
        s->load();
        QVERIFY(s->buttonBindings().isEmpty());
        QVERIFY(s->setButton(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0, CommandRef{QStringLiteral("Part Studio"), QStringLiteral("extrude")}));
        QVERIFY(!s->setButton(QString(), QStringLiteral("Part Studio"), 0, CommandRef{QStringLiteral("Part Studio"), QStringLiteral("extrude")})); // refused
        s.reset();
        auto again = make();
        again->load();
        QCOMPARE(again->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0)->baseId, QStringLiteral("extrude"));
        QVERIFY(again->clearButton(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0));
        QVERIFY(!again->clearButton(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0));
        again.reset();
        auto third = make();
        third->load();
        QVERIFY(third->buttonBindings().isEmpty());
    }

    void aDamagedBindingsEntryIsIgnored()
    {
        QFile f(settings);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"buttons\":{\"Onshape\":{\"Sketch\":{\"0\":{\"category\":\"Sketch\",\"id\":\"x\"},\"y\":5}}, \"Bad\":7}}");
        f.close();
        auto s = make();
        s->load();
        QCOMPARE(s->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Sketch"), 0)->baseId, QStringLiteral("x"));
        QCOMPARE(s->buttonBindings().toJson().keys(), QStringList{QStringLiteral("Onshape")});
    }

    void aBoundButtonRunsThePagesCommandThroughTheDaemon()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        Browser b(QStringLiteral("https://cad.onshape.com"));
        b.name = QStringLiteral("Onshape");
        b.commands = sampleCommands();
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(s->commands().contains(QStringLiteral("Onshape")), 3000);
        s->setButton(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 1, CommandRef{QStringLiteral("Part Studio"), QStringLiteral("fillet")});
        Q_EMIT core->button(1, true);
        QTRY_VERIFY_WITH_TIMEOUT(!b.lastWrite(QStringLiteral("commands.activeCommand")).isUndefined(), 3000);
        QCOMPARE(b.lastWrite(QStringLiteral("commands.activeCommand")), QJsonValue(QStringLiteral("Part Studio-fillet")));
    }

    void bindingsSavedBeforeTheServerStartsApplyWhenItDoes()
    {
        auto first = make();
        first->load();
        first->setButton(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0, CommandRef{QStringLiteral("Part Studio"), QStringLiteral("extrude")});
        first.reset();
        auto s = make();
        s->load();
        s->setEnabled(true);
        Browser b(QStringLiteral("https://cad.onshape.com"));
        b.name = QStringLiteral("Onshape");
        b.commands = sampleCommands();
        b.open(s->port());
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(s->commands().contains(QStringLiteral("Onshape")), 3000);
        Q_EMIT core->button(0, true);
        QTRY_VERIFY_WITH_TIMEOUT(!b.lastWrite(QStringLiteral("commands.activeCommand")).isUndefined(), 3000);
    }

    void theLastCommandListOfAnApplicationIsRememberedForTheSettingsPage()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        {
            Browser b(QStringLiteral("https://cad.onshape.com"));
            b.name = QStringLiteral("Onshape");
            b.commands = sampleCommands();
            b.open(s->port());
            QTRY_VERIFY_WITH_TIMEOUT(s->commands().contains(QStringLiteral("Onshape")), 3000);
            b.ws.close();
            QTRY_COMPARE_WITH_TIMEOUT(s->clientCount(), 0, 3000);
        }
        // the page is gone but its list is still there to configure buttons against
        QCOMPARE(s->commands().value(QStringLiteral("Onshape")).toObject().value(QStringLiteral("categories")).toArray().size(), 2);
        s.reset();
        auto again = make();
        again->load(); // and survives a restart
        QCOMPARE(again->commands().value(QStringLiteral("Onshape")).toObject().value(QStringLiteral("categories")).toArray().size(), 2);
    }

    void aDamagedCommandCacheIsIgnored()
    {
        QDir().mkpath(certs);
        QFile f(certs + QStringLiteral("/commands.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not json");
        f.close();
        auto s = make();
        s->load();
        QVERIFY(s->commands().isEmpty());
    }

    void aCommandCacheOfTheWrongShapeKeepsOnlyWhatIsValid()
    {
        QDir().mkpath(certs);
        QFile f(certs + QStringLiteral("/commands.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"Onshape\":{\"activeSet\":\"Sketch\",\"categories\":[{\"name\":\"Sketch\",\"commands\":[{\"id\":\"a\",\"label\":\"A\"},{\"id\":5},7]},{\"name\":3}]},"
                "\"Broken\":{\"categories\":\"x\"},\"Empty\":{},\"Str\":\"x\"}");
        f.close();
        auto s = make();
        s->load();
        QCOMPARE(s->commands().keys(), QStringList{QStringLiteral("Onshape")});
        const auto cats = s->commands().value(QStringLiteral("Onshape")).toObject().value(QStringLiteral("categories")).toArray();
        QCOMPARE(cats.size(), 1);
        QCOMPARE(cats.at(0).toObject().value(QStringLiteral("commands")).toArray().size(), 1);
    }

    // ---- suggested buttons for applications we know ----
    void connectOnshape(BridgeService &s, std::unique_ptr<Browser> &page, const QJsonObject &commands = sampleOnshapeCommands())
    {
        page = std::make_unique<Browser>(QStringLiteral("https://cad.onshape.com"));
        page->name = QStringLiteral("Onshape");
        page->commands = commands;
        page->open(s.port());
        QTRY_VERIFY_WITH_TIMEOUT(s.commands().contains(QStringLiteral("Onshape")), 3000);
    }

    void theFirstTimeOnshapeIsSeenItsButtonOneGetsAUsefulCommandPerContext()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        std::unique_ptr<Browser> page;
        connectOnshape(*s, page);
        QTRY_VERIFY(!s->buttonBindings().isEmpty());
        QCOMPARE(s->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0)->baseId, QStringLiteral("newSketch"));
        QCOMPARE(s->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Sketch"), 0)->baseId, QStringLiteral("DIMENSION"));
        QCOMPARE(s->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Assembly"), 0)->baseId, QStringLiteral("insertPartOrAssembly"));
        // button two is left alone: it keeps resetting the view
        QVERIFY(!s->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 1));
        // and the seeded buttons really run
        QTRY_COMPARE_WITH_TIMEOUT(s->activeClientCount(), 1, 3000);
        Q_EMIT core->button(0, true);
        QTRY_VERIFY_WITH_TIMEOUT(!page->lastWrite(QStringLiteral("commands.activeCommand")).isUndefined(), 3000);
        QCOMPARE(page->lastWrite(QStringLiteral("commands.activeCommand")), QJsonValue(QStringLiteral("Part Studio-newSketch")));
    }

    void suggestionsAreSeededOnlyOnce()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        {
            std::unique_ptr<Browser> page;
            connectOnshape(*s, page);
            QTRY_VERIFY(!s->buttonBindings().isEmpty());
        }
        QTRY_COMPARE(s->clientCount(), 0);
        // the user clears them all; seeing Onshape again must not bring them back, even after a restart
        for (const char *ctx : {"Part Studio", "Sketch", "Assembly"}) s->clearButton(QStringLiteral("Onshape"), QString::fromLatin1(ctx), 0);
        QVERIFY(s->buttonBindings().isEmpty());
        s.reset();
        auto again = make();
        again->load();
        again->setEnabled(true);
        std::unique_ptr<Browser> page;
        page = std::make_unique<Browser>(QStringLiteral("https://cad.onshape.com"));
        page->name = QStringLiteral("Onshape");
        page->commands = sampleOnshapeCommands(QStringLiteral("Sketch")); // a different tree, so the cache sees a change
        page->open(again->port());
        QTRY_COMPARE_WITH_TIMEOUT(again->activeClientCount(), 1, 3000);
        QTest::qWait(300);
        QVERIFY(again->buttonBindings().isEmpty());
    }

    void anApplicationWithBindingsAlreadyIsNotSeededAndIsRememberedAsConsidered()
    {
        auto s = make();
        s->load();
        s->setButton(QStringLiteral("Onshape"), QStringLiteral("Sketch"), 1, CommandRef{QStringLiteral("Sketch"), QStringLiteral("LINESEGMENT")}); // the user's own choice
        s->setEnabled(true);
        std::unique_ptr<Browser> page;
        connectOnshape(*s, page);
        QTest::qWait(300);
        QCOMPARE(s->buttonBindings().toJson().value(QStringLiteral("Onshape")).toObject().keys(), QStringList{QStringLiteral("Sketch")}); // untouched
        QVERIFY(!s->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0));
        // clearing it later does not trigger seeding either
        s->clearButton(QStringLiteral("Onshape"), QStringLiteral("Sketch"), 1);
        page->commands = {};
        page->ws.close();
        QTRY_COMPARE(s->clientCount(), 0);
        std::unique_ptr<Browser> second;
        connectOnshape(*s, second, sampleOnshapeCommands(QStringLiteral("Assembly")));
        QTest::qWait(300);
        QVERIFY(s->buttonBindings().isEmpty());
    }

    void suggestionsWhoseCommandsAreNotInTheTreeAreSkippedAndWaitForABetterTree()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        std::unique_ptr<Browser> poor;
        connectOnshape(*s, poor, sampleCommands()); // has neither Sketch/newSketch, Dimension nor Insert
        QTest::qWait(200);
        QVERIFY(s->buttonBindings().isEmpty());
        poor->ws.close();
        QTRY_COMPARE(s->clientCount(), 0);
        std::unique_ptr<Browser> rich;
        connectOnshape(*s, rich, sampleOnshapeCommands(QStringLiteral("Sketch")));
        QTRY_VERIFY(!s->buttonBindings().isEmpty()); // now it can
    }

    void applicationsWithoutSuggestionsAreLeftAlone()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        Browser b(QStringLiteral("https://driftlock.online"));
        b.commands = sampleOnshapeCommands(); // same commands, but this application has no suggestions
        b.open(s->port());
        QTRY_VERIFY_WITH_TIMEOUT(s->commands().contains(QStringLiteral("DRIFT//LOCK")), 3000);
        QTest::qWait(200);
        QVERIFY(s->buttonBindings().isEmpty());
        QVERIFY(!s->useSuggestedButtons(QStringLiteral("DRIFT//LOCK")));
        QCOMPARE(BridgeService::suggestedApplications(), QStringList{QStringLiteral("Onshape")});
    }

    void theUserCanAskForTheSuggestionsAgain()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        std::unique_ptr<Browser> page;
        connectOnshape(*s, page);
        QTRY_VERIFY(!s->buttonBindings().isEmpty());
        s->setButton(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0, CommandRef{QStringLiteral("Part Studio"), QStringLiteral("extrude")}); // changed their mind
        s->setButton(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 1, CommandRef{QStringLiteral("Part Studio"), QStringLiteral("extrude")}); // and used the second button
        s->clearButton(QStringLiteral("Onshape"), QStringLiteral("Assembly"), 0);
        QVERIFY(s->useSuggestedButtons(QStringLiteral("Onshape")));
        QCOMPARE(s->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0)->baseId, QStringLiteral("newSketch")); // restored
        QCOMPARE(s->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Assembly"), 0)->baseId, QStringLiteral("insertPartOrAssembly"));
        QCOMPARE(s->buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 1)->baseId, QStringLiteral("extrude")); // button two untouched
        QVERIFY(!s->useSuggestedButtons(QStringLiteral("Onshape"))); // already as suggested: nothing changed
    }

    void withoutAKnownCommandListNothingCanBeSuggested()
    {
        auto s = make();
        s->load();
        QVERIFY(!s->useSuggestedButtons(QStringLiteral("Onshape")));
        QVERIFY(s->buttonBindings().isEmpty());
    }

    void goingAwayStopsTheServer()
    {
        auto s = make();
        s->load();
        s->setEnabled(true);
        const quint16 p = s->port();
        s.reset();
        QCOMPARE(https(p, get(QStringLiteral("/")), 500).status, 0);
    }
};

QTEST_GUILESS_MAIN(TstBridgeService)
#include "tst_bridgeservice.moc"
