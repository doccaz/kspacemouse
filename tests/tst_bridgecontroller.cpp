// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// The conversation between a 3D-mouse driver and a web CAD, replayed from a recording of 3Dconnexion's own proxy
// talking to its three.js sample (reference/spacenav-ws/additional/har_captures), with the browser played by a script.
#include "bridgecontroller.h"
#include "commandtree.h"
#include "faketransport.h"
#include "viewmath.h"
#include "wampsession.h"

#include <QElapsedTimer>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTest>

using namespace ViewMath;

namespace {
const QString kTopic = QStringLiteral("3dconnexion:3dcontroller/controller0");
}

/// Plays the browser: answers the server's reads from a property table and records its writes.
struct FakeBrowser {
    FakeTransport *t;
    QHash<QString, QJsonValue> props;
    QList<std::pair<QString, QJsonValue>> writes;
    QStringList reads;
    bool answerBackwards = false;
    bool mute = false; ///< never answer (to test timeouts)
    bool ackWrites = true; ///< some pages (DRIFT//LOCK) apply updates without ever answering them
    bool knowsTransactions = true; ///< pages that do not (the three.js sample, DRIFT//LOCK) answer with an error
    int handled = 0;

    /// Answer everything the server has sent since the last call; returns how many calls were answered.
    int pump()
    {
        QList<QJsonArray> calls;
        for (; handled < t->sent.size(); ++handled) {
            const QJsonArray ev = t->at(handled);
            if (ev.at(0).toInt() == 8 && ev.at(2).isArray()) calls.append(ev.at(2).toArray());
        }
        if (answerBackwards) std::reverse(calls.begin(), calls.end());
        if (mute) return 0;
        for (const QJsonArray &c : calls) {
            const QString id = c.at(1).toString(), method = c.at(2).toString(), prop = c.at(4).toString();
            if (method == QStringLiteral("self:read")) {
                reads << prop;
                if (props.contains(prop)) t->inject(QJsonArray{3, id, props.value(prop)});
                else t->inject(QJsonArray{4, id, QStringLiteral("self:read#generic"), QString(prop + QStringLiteral(" unknown property"))});
            } else {
                writes.append({prop, c.size() > 5 ? c.at(5) : QJsonValue()});
                if (prop == QStringLiteral("view.affine") && c.size() > 5) props[prop] = c.at(5); // the page applies it at once
                if (prop == QStringLiteral("transaction") && !knowsTransactions) t->inject(QJsonArray{4, id, QStringLiteral("self:update#generic"), QStringLiteral("transaction unknown property")});
                else if (ackWrites) t->inject(QJsonArray{3, id, QJsonValue::Null});
            }
        }
        return calls.size();
    }
    /// Keep answering until the server has nothing more to say.
    void settle() { while (pump() > 0) {} }

    /// The names of the writes, in order, with transaction ids reduced to "begin"/"end".
    QStringList sequence() const
    {
        QStringList out;
        for (const auto &w : writes) {
            if (w.first == QStringLiteral("transaction")) out << (w.second.toInt() != 0 ? QStringLiteral("begin") : QStringLiteral("end"));
            else out << w.first;
        }
        return out;
    }
    QJsonValue lastWrite(const QString &prop) const
    {
        for (int i = writes.size() - 1; i >= 0; --i) if (writes.at(i).first == prop) return writes.at(i).second;
        return QJsonValue::Undefined;
    }
    int writeCount(const QString &prop) const
    {
        int n = 0;
        for (const auto &w : writes) n += w.first == prop;
        return n;
    }
};

class TstBridgeController : public QObject
{
    Q_OBJECT
    FakeTransport *t = nullptr;
    WampSession *s = nullptr;
    BridgeController *c = nullptr;
    FakeBrowser b;

    Mat4 viewAffine = identity();
    double clockMs = 1000;
    Feel feel;

    /// What one update should do to \a view: the reference step, scaled to the model and the time since the last one.
    Mat4 stepped(const Mat4 &view, const Motion &m, double dtSeconds = 1.0 / 60.0, Layout layout = Layout::TranslationInRow)
    {
        return navigate(view, shapeMotion(m, model, dtSeconds, feel), model, layout);
    }
    void expectNear(const std::optional<Mat4> &got, const Mat4 &want)
    {
        QVERIFY(got);
        for (size_t i = 0; i < 16; ++i) QVERIFY2(std::abs((*got)[i] - want[i]) < 1e-9, qPrintable(QStringLiteral("element %1: got %2, want %3").arg(i).arg((*got)[i]).arg(want[i])));
    }
    Extents model{-3, -0.75, 2.5, 0, 0.75, 5.5};

    void handshake(const QString &name = QStringLiteral("Onshape"), bool focus = true, const QJsonObject &extra = {})
    {
        s->begin(QStringLiteral("test"));
        t->inject("[1,\"3dx_rpc\",\"wss://127.51.68.120/3dconnexion#\"]");
        t->inject("[1,\"3dconnexion\",\"wss://127.51.68.120/3dconnexion\"]");
        t->inject("[1,\"self\",\"https://cad.onshape.com/\"]");
        t->inject("[2,\"m1\",\"3dx_rpc:create\",\"3dconnexion:3dmouse\",\"0.3.11\"]");
        t->inject(QJsonArray{2, QStringLiteral("c1"), QStringLiteral("3dx_rpc:create"), QStringLiteral("3dconnexion:3dcontroller"), QStringLiteral("mouse0"),
                             [&] { QJsonObject o{{QStringLiteral("version"), 0}, {QStringLiteral("name"), name}}; for (auto it = extra.begin(); it != extra.end(); ++it) o.insert(it.key(), it.value()); return o; }()});
        t->inject(QJsonArray{5, kTopic});
        if (focus) t->inject(QJsonArray{2, QStringLiteral("u1"), QStringLiteral("3dx_rpc:update"), kTopic, QJsonObject{{QStringLiteral("focus"), true}}});
        t->sent.clear(); b.handled = 0;
    }

private Q_SLOTS:
    void init()
    {
        t = new FakeTransport;
        s = new WampSession(t);
        c = new BridgeController(s);
        clockMs = 1000;
        feel = Feel{};
        c->setClock([this] { return clockMs; });
        c->setRestDelay(0); // most tests want the end of a gesture reported at once; the debounce has its own tests
        b = FakeBrowser{t, {}, {}, {}, false, false, true, true, 0};
        viewAffine = identity();
        b.props = {{QStringLiteral("view.perspective"), true},
                   {QStringLiteral("view.affine"), matToJson(viewAffine)},
                   {QStringLiteral("model.extents"), extentsToJson(model)},
                   {QStringLiteral("view.extents"), extentsToJson({-3, -2, -1000, 3, 2, 1000})},
                   {QStringLiteral("views.front"), matToJson(identity())}};
    }
    void cleanup() { delete c; delete s; delete t; }

    // ---- the handshake, as 3Dconnexion's own proxy answers it ----
    void answersTheHandshakeLikeTheRealProxy()
    {
        s->begin(QStringLiteral("kspacemouse"));
        QCOMPARE(t->at(0).at(0).toInt(), 0);
        t->inject("[1,\"3dx_rpc\",\"wss://127.51.68.120/3dconnexion#\"]");
        t->inject("[1,\"3dconnexion\",\"wss://127.51.68.120/3dconnexion\"]");
        t->inject("[1,\"self\",\"https://example.org/\"]");
        t->inject("[2,\"0.3uy1h4l77rf\",\"3dx_rpc:create\",\"3dconnexion:3dmouse\",\"0.3.11\"]");
        QCOMPARE(t->at(1).at(0).toInt(), 3);
        QCOMPARE(t->at(1).at(1).toString(), QStringLiteral("0.3uy1h4l77rf"));
        const QString mouse = t->at(1).at(2).toObject().value(QStringLiteral("connexion")).toString();
        QVERIFY(!mouse.isEmpty());

        t->inject(QJsonArray{2, QStringLiteral("0.paydocbsmr"), QStringLiteral("3dx_rpc:create"), QStringLiteral("3dconnexion:3dcontroller"), mouse,
                             QJsonObject{{QStringLiteral("version"), 0}, {QStringLiteral("name"), QStringLiteral("web_threejs.html")}}});
        QCOMPARE(t->at(2).at(0).toInt(), 3);
        QVERIFY(!t->at(2).at(2).toObject().value(QStringLiteral("instance")).isUndefined());
        QCOMPARE(c->clientName(), QStringLiteral("web_threejs.html"));
        QVERIFY(!c->active());
        t->inject(QJsonArray{5, kTopic});
        QVERIFY(c->subscribed());
        t->inject(QJsonArray{2, QStringLiteral("0.yg35qrvwlc"), QStringLiteral("3dx_rpc:update"), kTopic, QJsonObject{{QStringLiteral("focus"), true}}});
        QCOMPARE(t->last().at(0).toInt(), 3);
        QCOMPARE(t->last().at(2).toObject(), QJsonObject()); // the real proxy answers {}
        QVERIFY(c->focused());
    }

    void focusFollowsTheBrowser()
    {
        handshake();
        QVERIFY(c->focused());
        t->inject(QJsonArray{2, QStringLiteral("u2"), QStringLiteral("3dx_rpc:update"), kTopic, QJsonObject{{QStringLiteral("focus"), false}}});
        QVERIFY(!c->focused());
        t->inject(QJsonArray{2, QStringLiteral("u3"), QStringLiteral("3dx_rpc:update"), kTopic, QJsonObject{{QStringLiteral("focus"), true}}});
        QVERIFY(c->focused());
    }

    void updatesWithoutFocusKeepTheFocusAndNeverFail()
    {
        handshake();
        // DRIFT//LOCK registers its commands this way; we have no use for them yet but must answer politely.
        t->inject(QJsonArray{2, QStringLiteral("u9"), QStringLiteral("3dx_rpc:update"), kTopic,
                             QJsonObject{{QStringLiteral("commands"), QJsonObject{{QStringLiteral("activeSet"), QStringLiteral("driftlock")}}}}});
        QCOMPARE(t->last().at(0).toInt(), 3);
        QVERIFY(c->focused());
        t->inject(QJsonArray{2, QStringLiteral("u10"), QStringLiteral("3dx_rpc:update")});    // no arguments at all
        QCOMPARE(t->last().at(0).toInt(), 3);
    }

    void refusesToCreateAControllerForAMouseItNeverMade()
    {
        s->begin({});
        t->inject("[1,\"3dx_rpc\",\"wss://127.51.68.120/3dconnexion#\"]");
        t->inject("[1,\"3dconnexion\",\"wss://127.51.68.120/3dconnexion\"]");
        t->inject("[2,\"m1\",\"3dx_rpc:create\",\"3dconnexion:3dmouse\",\"0.3.11\"]"); // a real mouse exists, just not that one
        t->inject(QJsonArray{2, QStringLiteral("c1"), QStringLiteral("3dx_rpc:create"), QStringLiteral("3dconnexion:3dcontroller"), QStringLiteral("someone-elses-mouse"),
                             QJsonObject{{QStringLiteral("name"), QStringLiteral("Onshape")}}});
        QCOMPARE(t->last().at(0).toInt(), 4);
        QVERIFY(c->clientName().isEmpty());
    }

    void understandsAnyPrefixTheClientChoosesForTheSameThing()
    {
        s->begin({});
        t->inject("[1,\"3dx_rpc\",\"wss://127.51.68.120/3dconnexion#\"]");
        t->inject("[1,\"tdx\",\"wss://127.51.68.120/3dconnexion\"]");
        t->inject("[2,\"m1\",\"3dx_rpc:create\",\"tdx:3dmouse\",\"1.0\"]");
        QCOMPARE(t->last().at(0).toInt(), 3);
        t->inject(QJsonArray{2, QStringLiteral("c1"), QStringLiteral("3dx_rpc:create"), QStringLiteral("tdx:3dcontroller"), QStringLiteral("mouse0"),
                             QJsonObject{{QStringLiteral("name"), QStringLiteral("Onshape")}}});
        QCOMPARE(t->last().at(0).toInt(), 3);
        QCOMPARE(c->clientName(), QStringLiteral("Onshape"));
    }

    void refusesAnUnknownKindOfCreate()
    {
        s->begin({});
        t->inject("[1,\"3dx_rpc\",\"wss://127.51.68.120/3dconnexion#\"]");
        t->inject("[2,\"c1\",\"3dx_rpc:create\",\"3dconnexion:toaster\"]");
        QCOMPARE(t->last().at(0).toInt(), 4);
        t->inject("[2,\"c2\",\"3dx_rpc:create\"]"); // not even a kind
        QCOMPARE(t->last().at(0).toInt(), 4);
    }

    void aSecondControllerOnTheSameConnectionIsRefused()
    {
        handshake();
        t->inject(QJsonArray{2, QStringLiteral("c2"), QStringLiteral("3dx_rpc:create"), QStringLiteral("3dconnexion:3dcontroller"), QStringLiteral("mouse0"),
                             QJsonObject{{QStringLiteral("name"), QStringLiteral("Onshape")}}});
        QCOMPARE(t->last().at(0).toInt(), 4);
    }

    // ---- who may drive ----
    void onlyKnownClientsReceiveMotion_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("allowed");
        QTest::newRow("Onshape") << "Onshape" << true;
        QTest::newRow("three.js sample") << "WebThreeJS Sample" << true;
        QTest::newRow("DRIFT//LOCK") << "DRIFT//LOCK" << true;
        QTest::newRow("a stranger") << "Totally Legit CAD" << false;
        QTest::newRow("empty name") << "" << false;
        QTest::newRow("case matters") << "onshape" << false;
    }
    void onlyKnownClientsReceiveMotion()
    {
        QFETCH(QString, name);
        QFETCH(bool, allowed);
        handshake(name);
        QSignalSpy spy(c, &BridgeController::clientRefused);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        QCOMPARE(t->sent.size() > 0, allowed);
        QCOMPARE(c->active(), allowed);
        if (!allowed) QCOMPARE(spy.count(), 1);
    }

    void aRefusedClientIsReportedOnceNotOnEveryMotion()
    {
        handshake(QStringLiteral("Stranger"));
        QSignalSpy spy(c, &BridgeController::clientRefused);
        for (int i = 0; i < 20; ++i) { c->motion(Motion{0, 0, 0, 100, 0, 0}); c->button(0, true); }
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("Stranger"));
    }

    void theAllowListCanBeChanged()
    {
        c->setAllowedClients({QStringLiteral("My CAD")});
        handshake(QStringLiteral("Onshape"));
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        QCOMPARE(t->sent.size(), 0);
        cleanup(); init();
        c->setAllowedClients({QStringLiteral("My CAD")});
        handshake(QStringLiteral("My CAD"));
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        QVERIFY(t->sent.size() > 0);
    }

    // ---- motion ----
    void deviceAxesMapToTheViewsNaming()
    {
        const Motion m = BridgeController::fromDevice(1, 2, 3, 4, 5, 6);
        QCOMPARE(m.x, 1.0);
        QCOMPARE(m.y, 3.0); // device push/pull
        QCOMPARE(m.z, 2.0); // device lift
        QCOMPARE(m.pitch, 4.0);
        QCOMPARE(m.yaw, 5.0);
        QCOMPARE(m.roll, 6.0);
    }

    void nothingIsSentUntilTheBrowserSubscribedAndHasFocus()
    {
        s->begin({});
        t->inject("[1,\"3dx_rpc\",\"wss://127.51.68.120/3dconnexion#\"]");
        t->inject("[1,\"3dconnexion\",\"wss://127.51.68.120/3dconnexion\"]");
        t->inject("[2,\"m1\",\"3dx_rpc:create\",\"3dconnexion:3dmouse\",\"0.3.11\"]");
        t->sent.clear();
        c->motion(Motion{0, 0, 0, 100, 0, 0}); // no controller yet
        QCOMPARE(t->sent.size(), 0);
    }

    void focusedButNeverSubscribedSendsNothing()
    {
        s->begin({});
        t->inject("[1,\"3dx_rpc\",\"wss://127.51.68.120/3dconnexion#\"]");
        t->inject("[1,\"3dconnexion\",\"wss://127.51.68.120/3dconnexion\"]");
        t->inject("[2,\"m1\",\"3dx_rpc:create\",\"3dconnexion:3dmouse\",\"0.3.11\"]");
        t->inject(QJsonArray{2, QStringLiteral("c1"), QStringLiteral("3dx_rpc:create"), QStringLiteral("3dconnexion:3dcontroller"), QStringLiteral("mouse0"),
                             QJsonObject{{QStringLiteral("name"), QStringLiteral("Onshape")}}});
        t->inject(QJsonArray{2, QStringLiteral("u1"), QStringLiteral("3dx_rpc:update"), kTopic, QJsonObject{{QStringLiteral("focus"), true}}});
        QVERIFY(c->focused());
        QVERIFY(!c->subscribed());
        t->sent.clear();
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        c->button(0, true);
        QCOMPARE(t->sent.size(), 0);
    }

    void subscribedButUnfocusedSendsNothing()
    {
        handshake(QStringLiteral("Onshape"), false);
        QVERIFY(c->subscribed());
        QVERIFY(!c->focused());
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        QCOMPARE(t->sent.size(), 0);
    }

    void aFrameReadsEverythingAtOnceThenWritesTheNewView()
    {
        handshake();
        const Motion m{40, -30, 20, 120, -80, 10};
        c->motion(m);
        // the four reads (model, perspective, view and rotatable) leave together, not one after another
        QCOMPARE(t->sent.size(), 4);
        b.settle();
        // motion=true, then the frame inside a transaction (perspective: view.extents is left alone)
        QCOMPARE(b.sequence(), (QStringList{QStringLiteral("motion"), QStringLiteral("begin"), QStringLiteral("view.affine"), QStringLiteral("end")}));
        QCOMPARE(b.writes.at(0).second, QJsonValue(true));
        const Mat4 want = stepped(identity(), m);
        const auto got = matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(got);
        for (size_t i = 0; i < 16; ++i) QVERIFY(std::abs((*got)[i] - want[i]) < 1e-9);
        QCOMPARE(b.writeCount(QStringLiteral("view.extents")), 0);
    }

    void theAnswersMayComeBackInAnyOrder()
    {
        handshake();
        b.answerBackwards = true;
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        QVERIFY(b.writeCount(QStringLiteral("view.affine")) == 1);
    }

    void anOrthographicViewZoomsItsExtentsInsteadOfMovingTheCamera()
    {
        handshake();
        b.props[QStringLiteral("view.perspective")] = false;
        const Motion m{0, 200, 0, 0, 0, 0}; // push
        c->motion(m);
        b.settle();
        const auto ext = extentsFromJson(b.lastWrite(QStringLiteral("view.extents")));
        QVERIFY(ext);
        const Extents want = zoomExtentsBy({-3, -2, -1000, 3, 2, 1000}, zoomAmount(m.y, 1.0 / 60.0, feel));
        for (size_t i = 0; i < 6; ++i) QVERIFY(std::abs((*ext)[i] - want[i]) < 1e-9);
        QCOMPARE(b.writeCount(QStringLiteral("view.affine")), 1);
    }

    void aMotionBurstStartsWithMotionTrueOnlyOnce()
    {
        handshake();
        for (int i = 0; i < 4; ++i) { c->motion(Motion{0, 0, 0, 50, 0, 0}); b.settle(); }
        QCOMPARE(b.writeCount(QStringLiteral("motion")), 1);
        QCOMPARE(b.writeCount(QStringLiteral("view.affine")), 4);
    }

    void theViewKeepsMovingFromWhereTheBrowserReportsItIs()
    {
        handshake();
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        const Mat4 first = *matFromJson(b.props[QStringLiteral("view.affine")]);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        const Mat4 want = stepped(first, Motion{0, 0, 0, 100, 0, 0});
        const auto got = matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(got);
        for (size_t i = 0; i < 16; ++i) QVERIFY(std::abs((*got)[i] - want[i]) < 1e-9);
    }

    // ---- speeds follow the model's size and the time between updates ----
    void aSmallPartIsNotFlungAcrossTheScreen()
    {
        handshake();
        const Extents small{-0.075, -0.075, -0.075, 0.075, 0.075, 0.075};
        b.props[QStringLiteral("model.extents")] = extentsToJson(small);
        c->motion(Motion{100, 0, 0, 0, 0, 0});
        b.settle();
        const auto got = matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(got);
        const double moved = std::abs((*got)[12]); // the translation row of the identity view
        QVERIFY2(moved < 0.01, qPrintable(QStringLiteral("moved %1 for a part 0.15 across").arg(moved)));
        QVERIFY(moved > 0);
    }

    void stepsGrowWithTheTimeSinceTheLastUpdate()
    {
        handshake();
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        const Mat4 first = *matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        clockMs += 2000.0 / 60.0; // the page was slow: two sixtieths went by
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        expectNear(matFromJson(b.lastWrite(QStringLiteral("view.affine"))), stepped(first, Motion{0, 0, 0, 100, 0, 0}, 2.0 / 60.0));
    }

    void aLongStallDoesNotBecomeOneHugeLeap()
    {
        handshake();
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        const Mat4 first = *matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        clockMs += 5000;
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        expectNear(matFromJson(b.lastWrite(QStringLiteral("view.affine"))), stepped(first, Motion{0, 0, 0, 100, 0, 0}, 5.0)); // limited by shapeMotion to 6 frames
        const double six = shapeMotion(Motion{0, 0, 0, 100, 0, 0}, model, 5.0, feel).pitch;
        QCOMPARE(six, 600.0);
    }

    void aNewGestureStartsFromANormalStepNotFromTheTimeSinceTheLastOne()
    {
        handshake();
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        c->motion(Motion{}); // let go
        b.settle();
        clockMs += 30000; // half a minute later
        const Mat4 base = *matFromJson(b.props.value(QStringLiteral("view.affine")));
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        expectNear(matFromJson(b.lastWrite(QStringLiteral("view.affine"))), stepped(base, Motion{0, 0, 0, 100, 0, 0})); // one sixtieth, not 30 s
    }

    void theUsersFeelSettingsScaleTheirOwnMotion()
    {
        handshake();
        feel = Feel{2.0, 0.5, 1.0};
        c->setFeel(feel);
        QCOMPARE(c->feel().pan, 2.0);
        const Motion m{100, 0, 0, 100, 0, 0};
        c->motion(m);
        b.settle();
        expectNear(matFromJson(b.lastWrite(QStringLiteral("view.affine"))), stepped(identity(), m));
    }

    void theResponseShapesTheMotionBeforeAnythingElse()
    {
        handshake();
        const InputResponse r{10, 1.7};
        c->setResponse(r);
        QCOMPARE(c->response().curve, 1.7);
        const Motion m{100, 0, 0, 0, 0, 60};
        c->motion(m);
        b.settle();
        expectNear(matFromJson(b.lastWrite(QStringLiteral("view.affine"))), stepped(identity(), applyResponse(m, r)));
    }

    void aDeadZoneSilencesAWeakPushEvenForOrthographicZoom()
    {
        handshake();
        b.props[QStringLiteral("view.perspective")] = false;
        b.props[QStringLiteral("view.extents")] = extentsToJson({-3, -2, -1000, 3, 2, 1000});
        c->setResponse(InputResponse{20, 1});
        c->motion(Motion{0, 15, 0, 0, 0, 0}); // push/pull under the dead zone: no zoom written
        b.settle();
        QVERIFY(!b.lastWrite(QStringLiteral("view.extents")).isArray());
        c->motion(Motion{0, 120, 0, 0, 0, 0});
        b.settle();
        const auto ext = extentsFromJson(b.lastWrite(QStringLiteral("view.extents")));
        QVERIFY(ext);
        const Extents want = zoomExtentsBy({-3, -2, -1000, 3, 2, 1000}, zoomAmount(100, 1.0 / 60.0, Feel{})); // 120 - 20
        for (size_t i = 0; i < 6; ++i) QVERIFY(std::abs((*ext)[i] - want[i]) < 1e-9);
    }

    void theZoomKnobOnlyAffectsOrthographicZoom()
    {
        handshake();
        b.props[QStringLiteral("view.perspective")] = false;
        b.props[QStringLiteral("view.extents")] = extentsToJson({-3, -2, -1000, 3, 2, 1000});
        c->setFeel(Feel{1.0, 1.0, 3.0});
        c->motion(Motion{0, 100, 0, 0, 0, 0});
        b.settle();
        const auto ext = extentsFromJson(b.lastWrite(QStringLiteral("view.extents")));
        QVERIFY(ext);
        const Extents want = zoomExtentsBy({-3, -2, -1000, 3, 2, 1000}, zoomAmount(100, 1.0 / 60.0, Feel{1.0, 1.0, 3.0}));
        for (size_t i = 0; i < 6; ++i) QVERIFY(std::abs((*ext)[i] - want[i]) < 1e-9);
    }

    // ---- the layout a page announces ----
    void aPageThatSaysItIsRowMajorIsTreatedAsKeepingTranslationInTheLastColumn()
    {
        handshake(QStringLiteral("Onshape"), true, QJsonObject{{QStringLiteral("rowMajorOrder"), true}});
        Mat4 atOrigin = columnLayoutView();
        atOrigin[3] = atOrigin[7] = atOrigin[11] = 0; // nothing to give the layout away
        b.props[QStringLiteral("view.affine")] = matToJson(atOrigin);
        const Motion m{0, 0, 0, 100, 50, 0};
        c->motion(m);
        b.settle();
        expectNear(matFromJson(b.lastWrite(QStringLiteral("view.affine"))), stepped(atOrigin, m, 1.0 / 60.0, Layout::TranslationInColumn));
    }

    void aPageThatSaysItIsColumnMajorKeepsTheDefaultLayout()
    {
        handshake(QStringLiteral("Onshape"), true, QJsonObject{{QStringLiteral("rowMajorOrder"), false}});
        Mat4 atOrigin = columnLayoutView();
        atOrigin[3] = atOrigin[7] = atOrigin[11] = 0;
        b.props[QStringLiteral("view.affine")] = matToJson(atOrigin);
        const Motion m{0, 0, 0, 100, 50, 0};
        c->motion(m);
        b.settle();
        expectNear(matFromJson(b.lastWrite(QStringLiteral("view.affine"))), stepped(atOrigin, m));
    }

    void whatTheMatrixShowsBeatsWhatThePageSaid()
    {
        handshake(QStringLiteral("Onshape"), true, QJsonObject{{QStringLiteral("rowMajorOrder"), true}});
        const Mat4 rowView = transposed(columnLayoutView()); // clearly translation in the last row
        b.props[QStringLiteral("view.affine")] = matToJson(rowView);
        const Motion m{0, 0, 0, 100, 50, 0};
        c->motion(m);
        b.settle();
        expectNear(matFromJson(b.lastWrite(QStringLiteral("view.affine"))), stepped(rowView, m));
    }

    // ---- how a page lays out its view matrix ----
    static Mat4 columnLayoutView()
    {
        // a camera 10 units back and turned 90 degrees about y, with the translation in elements 3, 7, 11 (as DRIFT//LOCK keeps it)
        return {0, 0, 1, 1, 0, 1, 0, 2, -1, 0, 0, 10, 0, 0, 0, 1};
    }

    void aPageKeepingTranslationInTheLastColumnIsMovedInItsOwnLayout()
    {
        handshake();
        b.props[QStringLiteral("view.affine")] = matToJson(columnLayoutView());
        const Motion m{40, -30, 20, 120, -80, 10};
        c->motion(m);
        b.settle();
        const Mat4 want = stepped(columnLayoutView(), m, 1.0 / 60.0, Layout::TranslationInColumn);
        const auto got = matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(got);
        for (size_t i = 0; i < 16; ++i) QVERIFY2(std::abs((*got)[i] - want[i]) < 1e-9, qPrintable(QString::number(i)));
        // and what is written stays in the page's layout: the last row is still 0 0 0 1
        QCOMPARE((*got)[12], 0.0);
        QCOMPARE((*got)[13], 0.0);
        QCOMPARE((*got)[14], 0.0);
        QCOMPARE((*got)[15], 1.0);
    }

    void aPageKeepingTranslationInTheLastRowIsLeftAsItWas()
    {
        handshake();
        Mat4 rowView = transposed(columnLayoutView());
        b.props[QStringLiteral("view.affine")] = matToJson(rowView);
        const Motion m{40, -30, 20, 120, -80, 10};
        c->motion(m);
        b.settle();
        const Mat4 want = stepped(rowView, m);
        const auto got = matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(got);
        for (size_t i = 0; i < 16; ++i) QVERIFY2(std::abs((*got)[i] - want[i]) < 1e-9, qPrintable(QString::number(i)));
    }

    void theLayoutIsRememberedWhenAViewHasNoTranslationToGiveItAway()
    {
        handshake();
        b.props[QStringLiteral("view.affine")] = matToJson(columnLayoutView());
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        // the page now reports a camera exactly at the origin: still its layout
        Mat4 atOrigin = columnLayoutView();
        atOrigin[3] = atOrigin[7] = atOrigin[11] = 0;
        b.props[QStringLiteral("view.affine")] = matToJson(atOrigin);
        const Motion m{0, 0, 0, 100, 50, 0};
        c->motion(m);
        b.settle();
        const Mat4 want = stepped(atOrigin, m, 1.0 / 60.0, Layout::TranslationInColumn);
        const auto got = matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(got);
        for (size_t i = 0; i < 16; ++i) QVERIFY2(std::abs((*got)[i] - want[i]) < 1e-9, qPrintable(QString::number(i)));
    }

    void aPageThatChangesItsMindIsFollowed()
    {
        handshake();
        b.props[QStringLiteral("view.affine")] = matToJson(columnLayoutView());
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        const Mat4 rowView = transposed(columnLayoutView());
        b.props[QStringLiteral("view.affine")] = matToJson(rowView);
        const Motion m{0, 0, 0, 100, 50, 0};
        c->motion(m);
        b.settle();
        const Mat4 want = stepped(rowView, m);
        const auto got = matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(got);
        for (size_t i = 0; i < 16; ++i) QVERIFY2(std::abs((*got)[i] - want[i]) < 1e-9, qPrintable(QString::number(i)));
    }

    // ---- a fast puck and a slow browser ----
    void motionDuringAFrameCoalescesToTheLatest()
    {
        handshake();
        c->motion(Motion{0, 0, 0, 10, 0, 0}); // starts a frame, reads are out
        QCOMPARE(t->sent.size(), 4);
        for (int i = 1; i <= 50; ++i) c->motion(Motion{0, 0, 0, double(i), 0, 0}); // 50 more while we wait
        QCOMPARE(t->sent.size(), 4);                                               // nothing extra went out
        b.settle();
        // exactly two frames ran: the first and one carrying the last value (50)
        QCOMPARE(b.writeCount(QStringLiteral("view.affine")), 2);
        QCOMPARE(b.reads.count(QStringLiteral("view.affine")), 2);
    }

    void everyFinishedFrameReportsHowLongItTookAndHowManyEventsItAbsorbed()
    {
        handshake();
        QSignalSpy done(c, &BridgeController::frameFinished);
        c->motion(Motion{0, 0, 0, 10, 0, 0});
        for (int i = 0; i < 4; ++i) c->motion(Motion{0, 0, 0, 20, 0, 0}); // arrive while the first is out
        b.settle();
        QCOMPARE(done.count(), 2);
        QVERIFY(done.at(0).at(0).toInt() >= 0);
        QCOMPARE(done.at(0).at(1).toInt(), 1);   // the first frame carried one event
        QCOMPARE(done.at(1).at(1).toInt(), 4);   // the second stood in for the four that were coalesced
        QCOMPARE(done.at(0).at(2).toBool(), true);
    }

    void theCoalescedFrameUsesTheLatestValueNotAnAverage()
    {
        handshake();
        c->motion(Motion{0, 0, 0, 10, 0, 0});
        c->motion(Motion{0, 0, 0, 77, 0, 0});
        c->motion(Motion{0, 0, 0, 33, 0, 0});
        // answer the first frame, remember its result as the browser's new view
        b.pump(); // the 3 reads
        b.pump(); // the first frame's writes arrive (and are applied); its queued successor reads the result
        const Mat4 afterFirst = *matFromJson(b.props[QStringLiteral("view.affine")]);
        b.settle();
        const Mat4 want = stepped(afterFirst, Motion{0, 0, 0, 33, 0, 0});
        const auto got = matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(got);
        for (size_t i = 0; i < 16; ++i) QVERIFY(std::abs((*got)[i] - want[i]) < 1e-9);
    }

    void aBrowserThatStopsAnsweringNeverFreezesTheBridgeForGood()
    {
        s->setRpcTimeout(40);
        handshake();
        b.mute = true;
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.pump();
        QTRY_VERIFY_WITH_TIMEOUT(!c->busy(), 1500);
        b.mute = false;
        c->motion(Motion{0, 0, 0, 100, 0, 0}); // works again
        b.settle();
        QCOMPARE(b.writeCount(QStringLiteral("view.affine")), 1);
    }

    void aFailedReadAbortsTheFrameAndTheNextOneWorks()
    {
        handshake();
        const QJsonValue good = b.props.take(QStringLiteral("view.affine"));
        QSignalSpy failed(c, &BridgeController::frameFailed);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        QCOMPARE(failed.count(), 1);
        QCOMPARE(b.writes.size(), 0);   // wrote nothing based on incomplete data
        QVERIFY(!c->busy());
        b.props[QStringLiteral("view.affine")] = good;
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        QCOMPARE(b.writeCount(QStringLiteral("view.affine")), 1);
    }

    void severalFailingReadsReportTheFrameOnlyOnce()
    {
        handshake();
        b.props.clear(); // all three reads fail
        QSignalSpy failed(c, &BridgeController::frameFailed);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        QCOMPARE(failed.count(), 1);
        QVERIFY(!c->busy());
    }

    void aRejectedWriteIsIgnoredAndDoesNotWedgeTheBridge()
    {
        handshake();
        QSignalSpy failed(c, &BridgeController::frameFailed);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.pump(); // answer the reads
        QList<QString> ids;
        for (; b.handled < t->sent.size(); ++b.handled) ids << t->at(b.handled).at(2).toArray().at(1).toString();
        QVERIFY(!ids.isEmpty());
        for (const QString &id : ids) t->inject(QJsonArray{4, id, QStringLiteral("self:update#generic"), QStringLiteral("nope")});
        QCOMPARE(failed.count(), 0); // writes are not waited for, so there is nobody to fail
        QVERIFY(!c->busy());
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        QVERIFY(c->busy()); // still working
    }

    void aPageThatNeverAcknowledgesWritesIsNotSlowedDown()
    {
        // DRIFT//LOCK applies view updates and never answers them. Waiting for answers made every frame take a full
        // timeout: the view jumped once every few seconds.
        handshake();
        b.ackWrites = false;
        QElapsedTimer clock;
        clock.start();
        for (int i = 0; i < 20; ++i) {
            c->motion(Motion{0, 0, 0, 100, 0, 0});
            b.settle();
            QVERIFY2(!c->busy(), qPrintable(QStringLiteral("still busy after frame %1").arg(i)));
        }
        QVERIFY2(clock.elapsed() < 500, qPrintable(QStringLiteral("20 frames took %1 ms").arg(clock.elapsed())));
        QCOMPARE(b.writeCount(QStringLiteral("view.affine")), 20);
    }

    void aFrameIsOverAsSoonAsItsWritesAreSent()
    {
        handshake();
        b.ackWrites = false;
        QSignalSpy done(c, &BridgeController::frameFinished);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        QCOMPARE(done.count(), 1);
        QVERIFY(done.at(0).at(0).toInt() < 200);
        QVERIFY(done.at(0).at(2).toBool());
    }

    void garbageInsteadOfAMatrixAbortsTheFrame()
    {
        handshake();
        b.props[QStringLiteral("view.affine")] = QJsonArray{1, 2, 3};
        QSignalSpy failed(c, &BridgeController::frameFailed);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        QCOMPARE(failed.count(), 1);
        QCOMPARE(b.writes.size(), 0);
        b.props[QStringLiteral("view.affine")] = QStringLiteral("nope");
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        QCOMPARE(failed.count(), 2);
        QCOMPARE(b.writes.size(), 0);
    }

    void aPageThatSaysItsViewCannotRotateIsOnlyPannedAndZoomed()
    {
        handshake();
        b.props[QStringLiteral("view.rotatable")] = false;
        c->motion(Motion{100, 0, 50, 200, 150, 120}); // slide and tilt/twist/roll
        b.settle();
        const Mat4 now = *matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        // the camera still turned not at all: its 3x3 stays the identity
        for (int r = 0; r < 3; ++r)
            for (int col = 0; col < 3; ++col) QVERIFY2(std::abs(now[r * 4 + col] - (r == col ? 1.0 : 0.0)) < 1e-9, "the view rotated");
        // but it did move
        QVERIFY(std::abs(now[12]) > 1e-6 || std::abs(now[13]) > 1e-6 || std::abs(now[14]) > 1e-6);
    }

    void aRotatableViewStillRotates()
    {
        handshake();
        b.props[QStringLiteral("view.rotatable")] = true;
        c->motion(Motion{0, 0, 0, 200, 0, 0});
        b.settle();
        const Mat4 now = *matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(std::abs(now[5] - 1.0) > 1e-6 || std::abs(now[6]) > 1e-6); // the camera tilted
    }

    void aPageThatDoesNotKnowRotatableOrAnswersOddlyStillRotatesAndIsNotFailed()
    {
        handshake();
        QSignalSpy failed(c, &BridgeController::frameFailed);
        // (the default fake page does not know the property: it answers with an error)
        c->motion(Motion{0, 0, 0, 200, 0, 0});
        b.settle();
        QCOMPARE(failed.count(), 0);
        const Mat4 first = *matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(std::abs(first[5] - 1.0) > 1e-6 || std::abs(first[6]) > 1e-6);
        b.props[QStringLiteral("view.rotatable")] = QStringLiteral("yes"); // not a boolean
        c->motion(Motion{0, 0, 0, 200, 0, 0});
        b.settle();
        QCOMPARE(failed.count(), 0);
        QCOMPARE(b.writeCount(QStringLiteral("view.affine")), 2);
        const Mat4 second = *matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(second != first); // still turning
    }

    void theRotatableAnswerIsReadAgainOnEveryFrameSoThePageCanChangeItsMind()
    {
        handshake();
        b.props[QStringLiteral("view.rotatable")] = false;
        c->motion(Motion{0, 0, 0, 200, 0, 0});
        b.settle();
        const Mat4 flat = *matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(std::abs(flat[5] - 1.0) < 1e-9);
        b.props[QStringLiteral("view.rotatable")] = true;
        c->motion(Motion{0, 0, 0, 200, 0, 0});
        b.settle();
        const Mat4 turned = *matFromJson(b.lastWrite(QStringLiteral("view.affine")));
        QVERIFY(std::abs(turned[5] - 1.0) > 1e-6 || std::abs(turned[6]) > 1e-6);
        QCOMPARE(b.reads.count(QStringLiteral("view.rotatable")), 2);
    }

    void aMissingPerspectiveAnswerIsNotGuessed()
    {
        handshake();
        b.props.remove(QStringLiteral("view.perspective"));
        QSignalSpy failed(c, &BridgeController::frameFailed);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        QCOMPARE(failed.count(), 1);
        QCOMPARE(b.writes.size(), 0);
    }

    void losingFocusMidFrameStillFinishesTheFrameButSendsNoMore()
    {
        handshake();
        c->motion(Motion{0, 0, 0, 10, 0, 0});
        c->motion(Motion{0, 0, 0, 20, 0, 0}); // queued
        t->inject(QJsonArray{2, QStringLiteral("u2"), QStringLiteral("3dx_rpc:update"), kTopic, QJsonObject{{QStringLiteral("focus"), false}}});
        b.settle();
        QCOMPARE(b.writeCount(QStringLiteral("view.affine")), 1); // the frame under way completed, the queued one was dropped
    }

    void theBrowserClosingMidFrameIsHarmless()
    {
        handshake();
        c->motion(Motion{0, 0, 0, 10, 0, 0});
        c->motion(Motion{0, 0, 0, 20, 0, 0});
        QSignalSpy failed(c, &BridgeController::frameFailed);
        t->close();
        QVERIFY(!c->busy());
        QVERIFY(!c->active());
        QCOMPARE(failed.count(), 0); // a closed browser is not a failed frame
        c->motion(Motion{0, 0, 0, 20, 0, 0}); // nobody home: no crash, nothing sent
        QCOMPARE(t->sent.size(), 4);
    }

    // ---- rest ----
    void returningToRestTellsTheBrowserMotionEnded()
    {
        handshake();
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        c->motion(Motion{});
        b.settle();
        QCOMPARE(b.writes.last().first, QStringLiteral("motion"));
        QCOMPARE(b.writes.last().second, QJsonValue(false));
        // a second rest report does nothing, and a new burst starts with motion=true again
        const int n = b.writes.size();
        c->motion(Motion{});
        b.settle();
        QCOMPARE(b.writes.size(), n);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        QCOMPARE(b.writeCount(QStringLiteral("motion")), 3);
    }

    void restBeforeAnyMotionSendsNothing()
    {
        handshake();
        c->motion(Motion{});
        QCOMPARE(t->sent.size(), 0);
    }

    void restQueuedBehindAFrameStillArrives()
    {
        handshake();
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        c->motion(Motion{}); // the puck was let go while the browser was busy
        b.settle();
        QCOMPARE(b.writes.last().first, QStringLiteral("motion"));
        QCOMPARE(b.writes.last().second, QJsonValue(false));
    }

    // ---- each update is one transaction, as 3Dconnexion's own driver sends it ----
    void everyFrameIsWrappedInATransaction()
    {
        handshake();
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        QCOMPARE(b.sequence(), (QStringList{QStringLiteral("motion"), QStringLiteral("begin"), QStringLiteral("view.affine"), QStringLiteral("end"),
                                            QStringLiteral("begin"), QStringLiteral("view.affine"), QStringLiteral("end")}));
    }

    void transactionIdsAreNonZeroAndDifferFromFrameToFrame()
    {
        handshake();
        for (int i = 0; i < 3; ++i) { c->motion(Motion{0, 0, 0, 100, 0, 0}); b.settle(); }
        QList<int> ids;
        for (const auto &w : b.writes) if (w.first == QStringLiteral("transaction") && w.second.toInt() != 0) ids << w.second.toInt();
        QCOMPARE(ids.size(), 3);
        QVERIFY(ids.at(0) > 0 && ids.at(1) > ids.at(0) && ids.at(2) > ids.at(1));
        QCOMPARE(b.writes.at(b.writes.size() - 1).second, QJsonValue(0)); // and the last thing sent closes it
    }

    void anOrthographicFrameWritesTheExtentsInsideTheSameTransaction()
    {
        handshake();
        b.props[QStringLiteral("view.perspective")] = false;
        b.props[QStringLiteral("view.extents")] = extentsToJson({-3, -2, -1000, 3, 2, 1000});
        c->motion(Motion{0, 100, 0, 0, 0, 0}); // push: zooms
        b.settle();
        QCOMPARE(b.sequence(), (QStringList{QStringLiteral("motion"), QStringLiteral("begin"), QStringLiteral("view.extents"), QStringLiteral("view.affine"), QStringLiteral("end")}));
    }

    void anUnchangedViewBoxIsNotRewrittenEveryFrame()
    {
        handshake();
        b.props[QStringLiteral("view.perspective")] = false;
        b.props[QStringLiteral("view.extents")] = extentsToJson({-3, -2, -1000, 3, 2, 1000});
        c->motion(Motion{50, 0, 0, 0, 0, 80}); // slide and roll, but no push or pull
        b.settle();
        QCOMPARE(b.writeCount(QStringLiteral("view.extents")), 0);
        QCOMPARE(b.writeCount(QStringLiteral("view.affine")), 1);
    }

    void aButtonResetIsOneTransactionToo()
    {
        handshake();
        c->button(0, true);
        b.settle();
        QCOMPARE(b.sequence(), (QStringList{QStringLiteral("begin"), QStringLiteral("view.affine"), QStringLiteral("view.extents"), QStringLiteral("end")}));
    }

    void theEndOfAGestureIsNotInATransaction()
    {
        handshake();
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        c->motion(Motion{});
        b.settle();
        QCOMPARE(b.sequence().last(), QStringLiteral("motion"));
        QCOMPARE(b.sequence().mid(b.sequence().size() - 2).first(), QStringLiteral("end"));
    }

    void aPageThatDoesNotKnowTransactionsIsNotBothered()
    {
        handshake();
        b.knowsTransactions = false; // answers "unknown property", as the game and the three.js sample do
        QSignalSpy failed(c, &BridgeController::frameFailed);
        for (int i = 0; i < 3; ++i) { c->motion(Motion{0, 0, 0, 100, 0, 0}); b.settle(); }
        QCOMPARE(failed.count(), 0);
        QCOMPARE(b.writeCount(QStringLiteral("view.affine")), 3);
        QVERIFY(!c->busy());
    }

    // ---- a gesture does not end every time the puck passes through rest ----
    void restDelayDefaultsToAQuarterSecond()
    {
        BridgeController fresh(s);
        QCOMPARE(fresh.restDelay(), 250);
    }

    void aBriefPauseInsideAGestureDoesNotEndIt()
    {
        handshake();
        c->setRestDelay(150);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        c->motion(Motion{});                       // the hand crosses the dead zone...
        QTest::qWait(40);
        b.settle();
        c->motion(Motion{0, 0, 0, 100, 0, 0});     // ...and keeps going
        b.settle();
        QTest::qWait(250);                         // well past the delay of the first rest report
        b.settle();
        QCOMPARE(b.writeCount(QStringLiteral("motion")), 1);       // started once
        QVERIFY(!b.writes.contains({QStringLiteral("motion"), QJsonValue(false)}));
        QCOMPARE(b.writeCount(QStringLiteral("view.affine")), 2);
    }

    void theGestureEndsOnlyAfterTheDelayAndOnlyOnce()
    {
        handshake();
        c->setRestDelay(120);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        c->motion(Motion{});
        c->motion(Motion{});
        c->motion(Motion{}); // the puck keeps reporting rest
        QTest::qWait(40);
        b.settle();
        QVERIFY(!b.writes.contains({QStringLiteral("motion"), QJsonValue(false)})); // not yet
        QTRY_VERIFY_WITH_TIMEOUT((b.settle(), b.writes.contains({QStringLiteral("motion"), QJsonValue(false)})), 1500);
        QTest::qWait(300);
        b.settle();
        int falses = 0;
        for (const auto &w : b.writes) falses += w.first == QStringLiteral("motion") && w.second == QJsonValue(false);
        QCOMPARE(falses, 1);
    }

    void restReportsKeepPushingTheEndBack()
    {
        handshake();
        c->setRestDelay(120);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        for (int i = 0; i < 6; ++i) { c->motion(Motion{}); QTest::qWait(30); } // 180 ms of rest reports, each within the delay of the last
        b.settle();
        QVERIFY(!b.writes.contains({QStringLiteral("motion"), QJsonValue(false)}));
    }

    void aNewGestureAfterTheEndStartsWithMotionTrueAgain()
    {
        handshake();
        c->setRestDelay(40);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        c->motion(Motion{});
        QTRY_VERIFY_WITH_TIMEOUT((b.settle(), b.writes.contains({QStringLiteral("motion"), QJsonValue(false)})), 1500);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        QCOMPARE(b.writeCount(QStringLiteral("motion")), 3); // true, false, true
    }

    void lettingGoWhileTheBrowserIsBusyDropsTheStaleMoveButStillEnds()
    {
        handshake();
        c->setRestDelay(40);
        c->motion(Motion{0, 0, 0, 100, 0, 0}); // frame under way
        c->motion(Motion{0, 0, 0, 200, 0, 0}); // queued behind it
        c->motion(Motion{});                   // let go: the queued move is stale
        b.settle();
        QCOMPARE(b.writeCount(QStringLiteral("view.affine")), 1);
        QTRY_VERIFY_WITH_TIMEOUT((b.settle(), b.writes.contains({QStringLiteral("motion"), QJsonValue(false)})), 1500);
    }

    void noEndIsSentToAPageThatWentAwayInTheMeantime()
    {
        handshake();
        c->setRestDelay(40);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        c->motion(Motion{});
        t->close();
        const int before = t->sent.size();
        QTest::qWait(150);
        QCOMPARE(t->sent.size(), before);
    }

    void noEndIsSentOnceThePageLostFocus()
    {
        handshake();
        c->setRestDelay(40);
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        b.settle();
        c->motion(Motion{});
        t->inject(QJsonArray{2, QStringLiteral("u2"), QStringLiteral("3dx_rpc:update"), kTopic, QJsonObject{{QStringLiteral("focus"), false}}});
        const int before = t->sent.size();
        QTest::qWait(150);
        QCOMPARE(t->sent.size(), before);
    }

    // ---- buttons that run the page's own commands ----
    static QJsonObject treeUpdate(bool prefixed, const QString &activeSet)
    {
        auto cmd = [&](const QString &cat, const QString &id, const QString &label) {
            const QString full = prefixed ? QString(cat + QLatin1Char('-') + id) : id;
            return QJsonObject{{QStringLiteral("id"), full}, {QStringLiteral("label"), label}, {QStringLiteral("type"), 2}};
        };
        auto cat = [&](const QString &name, const QJsonArray &cmds) {
            return QJsonObject{{QStringLiteral("id"), name}, {QStringLiteral("label"), name}, {QStringLiteral("type"), 0},
                               {QStringLiteral("nodes"), QJsonArray{QJsonObject{{QStringLiteral("id"), QString(QStringLiteral("Action_Id_") + name)}, {QStringLiteral("label"), QStringLiteral("Commands")}, {QStringLiteral("type"), 1}, {QStringLiteral("nodes"), cmds}}}}};
        };
        return QJsonObject{{QStringLiteral("commands"), QJsonObject{{QStringLiteral("activeSet"), activeSet},
            {QStringLiteral("tree"), QJsonObject{{QStringLiteral("nodes"), QJsonArray{
                cat(QStringLiteral("Sketch"), {cmd(QStringLiteral("Sketch"), QStringLiteral("LINESEGMENT"), QStringLiteral("Line"))}),
                cat(QStringLiteral("Part Studio"), {cmd(QStringLiteral("Part Studio"), QStringLiteral("extrude"), QStringLiteral("Extrude")), cmd(QStringLiteral("Part Studio"), QStringLiteral("fillet"), QStringLiteral("Fillet"))})}}}}}}};
    }
    void pageSends(const QJsonObject &update)
    {
        t->inject(QJsonArray{2, QStringLiteral("cmd%1").arg(t->sent.size()), QStringLiteral("3dx_rpc:update"), kTopic, update});
        t->sent.clear(); // the answer
        b.handled = 0;
    }
    static ButtonBindings bound()
    {
        ButtonBindings bb;
        bb.set(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0, CommandRef{QStringLiteral("Part Studio"), QStringLiteral("extrude")});
        bb.set(QStringLiteral("Onshape"), QStringLiteral("Sketch"), 0, CommandRef{QStringLiteral("Sketch"), QStringLiteral("LINESEGMENT")});
        bb.set(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 1, CommandRef{QStringLiteral("Part Studio"), QStringLiteral("gone")}); // not in the tree
        return bb;
    }

    void theControllerKeepsTheCommandTheyRegisterAndSaysWhenItChanges()
    {
        handshake();
        QSignalSpy changed(c, &BridgeController::commandsChanged);
        pageSends(treeUpdate(true, QStringLiteral("Part Studio")));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(c->commandTree().activeSet(), QStringLiteral("Part Studio"));
        QCOMPARE(c->commandTree().categories().size(), 2);
        pageSends(treeUpdate(true, QStringLiteral("Part Studio"))); // identical
        QCOMPARE(changed.count(), 1);
        pageSends(QJsonObject{{QStringLiteral("commands"), QJsonObject{{QStringLiteral("activeSet"), QStringLiteral("Sketch")}}}});
        QCOMPARE(changed.count(), 2);
        QCOMPARE(c->commandTree().activeSet(), QStringLiteral("Sketch"));
        QCOMPARE(c->commandTree().categories().size(), 2); // the lists stayed
    }

    void aBoundButtonRunsTheCommandNotTheReset()
    {
        handshake();
        pageSends(treeUpdate(true, QStringLiteral("Part Studio")));
        c->setButtonBindings(bound());
        c->button(0, true);
        QCOMPARE(t->sent.size(), 1);   // one message: nothing was read first
        b.settle();
        QCOMPARE(b.sequence(), QStringList{QStringLiteral("commands.activeCommand")});
        QCOMPARE(b.writes.at(0).second, QJsonValue(QStringLiteral("Part Studio-extrude"))); // the id the page uses right now
    }

    void theContextDecidesWhichCommandAButtonRuns()
    {
        handshake();
        pageSends(treeUpdate(true, QStringLiteral("Part Studio")));
        c->setButtonBindings(bound());
        pageSends(QJsonObject{{QStringLiteral("commands"), QJsonObject{{QStringLiteral("activeSet"), QStringLiteral("Sketch")}}}});
        c->button(0, true);
        b.settle();
        QCOMPARE(b.writes.last().second, QJsonValue(QStringLiteral("Sketch-LINESEGMENT")));
    }

    void theIdFollowsWhateverFormTheCurrentTreeUses()
    {
        handshake();
        pageSends(treeUpdate(false, QStringLiteral("Part Studio"))); // plain ids, as Onshape sends first
        c->setButtonBindings(bound());
        c->button(0, true);
        b.settle();
        QCOMPARE(b.writes.last().second, QJsonValue(QStringLiteral("extrude")));
        pageSends(treeUpdate(true, QStringLiteral("Part Studio")));  // later it re-sends them prefixed
        c->button(0, true);
        b.settle();
        QCOMPARE(b.writes.last().second, QJsonValue(QStringLiteral("Part Studio-extrude")));
    }

    void anUnboundButtonStillResetsTheView()
    {
        handshake();
        pageSends(treeUpdate(true, QStringLiteral("Part Studio")));
        c->setButtonBindings(bound());
        c->button(5, true);
        b.settle();
        QCOMPARE(b.sequence(), (QStringList{QStringLiteral("begin"), QStringLiteral("view.affine"), QStringLiteral("view.extents"), QStringLiteral("end")}));
    }

    void aBoundButtonWhoseCommandIsGoneDoesNothingRatherThanSomethingElse()
    {
        handshake();
        pageSends(treeUpdate(true, QStringLiteral("Part Studio")));
        c->setButtonBindings(bound());
        c->button(1, true); // bound to a command the tree no longer has
        b.settle();
        QCOMPARE(t->sent.size(), 0);
        QCOMPARE(b.writes.size(), 0);
    }

    void withoutAnyCommandListTheContextIsUnknownSoTheButtonKeepsResetting()
    {
        handshake();
        c->setButtonBindings(bound());
        c->button(0, true);
        b.settle();
        QCOMPARE(b.sequence().first(), QStringLiteral("begin")); // the reset, not a command
        QVERIFY(!b.sequence().contains(QStringLiteral("commands.activeCommand")));
    }

    void bindingsOfOtherApplicationsDoNotApply()
    {
        handshake(QStringLiteral("DRIFT//LOCK"));
        pageSends(treeUpdate(true, QStringLiteral("Part Studio")));
        c->setButtonBindings(bound()); // these are Onshape's
        c->button(0, true);
        b.settle();
        QCOMPARE(b.sequence().first(), QStringLiteral("begin")); // so it is the reset
    }

    void releasingOrNotBeingDrivenRunsNothing()
    {
        handshake();
        pageSends(treeUpdate(true, QStringLiteral("Part Studio")));
        c->setButtonBindings(bound());
        c->button(0, false);
        QCOMPARE(t->sent.size(), 0);
        t->inject(QJsonArray{2, QStringLiteral("f9"), QStringLiteral("3dx_rpc:update"), kTopic, QJsonObject{{QStringLiteral("focus"), false}}});
        t->sent.clear();
        c->button(0, true);
        QCOMPARE(t->sent.size(), 0);
    }

    void aCommandIsNotHeldUpByAFrameInFlight()
    {
        handshake();
        pageSends(treeUpdate(true, QStringLiteral("Part Studio")));
        c->setButtonBindings(bound());
        c->motion(Motion{0, 0, 0, 100, 0, 0}); // reads are out, unanswered
        const int before = t->sent.size();
        c->button(0, true);
        QCOMPARE(t->sent.size(), before + 1);  // went out at once
        QCOMPARE(t->last().at(2).toArray().at(2).toString(), QStringLiteral("self:update"));
        QCOMPARE(t->last().at(2).toArray().at(4).toString(), QStringLiteral("commands.activeCommand"));
    }

    // ---- buttons ----
    void aButtonPressFramesTheModelInTheFrontView()
    {
        handshake();
        QJsonArray front{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 5, 6, -7, 1};
        b.props[QStringLiteral("views.front")] = front;
        c->button(0, true);
        b.settle();
        QCOMPARE(b.lastWrite(QStringLiteral("view.affine")), QJsonValue(front));
        const auto ext = extentsFromJson(b.lastWrite(QStringLiteral("view.extents")));
        QVERIFY(ext);
        const Extents want = framedExtents(model);
        for (size_t i = 0; i < 6; ++i) QVERIFY(std::abs((*ext)[i] - want[i]) < 1e-9);
    }

    void releasingAButtonDoesNothing()
    {
        handshake();
        c->button(0, false);
        QCOMPARE(t->sent.size(), 0);
    }

    void buttonsAreIgnoredWithoutFocus()
    {
        handshake(QStringLiteral("Onshape"), false);
        c->button(0, true);
        QCOMPARE(t->sent.size(), 0);
    }

    void aButtonDuringAFrameIsRunAfterIt()
    {
        handshake();
        c->motion(Motion{0, 0, 0, 100, 0, 0});
        c->button(0, true);
        b.settle();
        QCOMPARE(b.writeCount(QStringLiteral("view.affine")), 2); // the motion's and the reset's
        QCOMPARE(b.sequence().mid(b.sequence().size() - 4), (QStringList{QStringLiteral("begin"), QStringLiteral("view.affine"), QStringLiteral("view.extents"), QStringLiteral("end")})); // the reset ran last
    }

    void aFailingFrontViewReadDoesNotLeaveTheViewHalfReset()
    {
        handshake();
        b.props.remove(QStringLiteral("views.front"));
        QSignalSpy failed(c, &BridgeController::frameFailed);
        c->button(0, true);
        b.settle();
        QCOMPARE(failed.count(), 1);
        QCOMPARE(b.writes.size(), 0);
    }
};

QTEST_GUILESS_MAIN(TstBridgeController)
#include "tst_bridgecontroller.moc"
