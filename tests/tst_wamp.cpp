// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// The WAMP v1 layer the 3Dconnexion web clients speak (Onshape, the DRIFT//LOCK game, 3Dconnexion's own samples).
// Message shapes come from recorded traffic (see tests/data/handshake.json) and the WAMP v1 spec.
#include "faketransport.h"
#include "wamp.h"
#include "wampsession.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTest>

using namespace Wamp;

class TstWamp : public QObject
{
    Q_OBJECT
    FakeTransport *t = nullptr;
    WampSession *s = nullptr;

private Q_SLOTS:
    void init()
    {
        t = new FakeTransport;
        s = new WampSession(t);
    }
    void cleanup() { delete s; delete t; }

    // ---- codec ----
    void parsesEveryMessageTypeTheClientsSend()
    {
        auto m = parse("[1,\"3dx_rpc\",\"wss://127.51.68.120/3dconnexion#\"]");
        QVERIFY(m && m->type == MessageType::Prefix);
        QCOMPARE(m->fields.at(0).toString(), QStringLiteral("3dx_rpc"));
        m = parse("[2,\"0.3uy1h4l77rf\",\"3dx_rpc:create\",\"3dconnexion:3dmouse\",\"0.3.11\"]");
        QVERIFY(m && m->type == MessageType::Call);
        QCOMPARE(callId(*m), QStringLiteral("0.3uy1h4l77rf"));
        QCOMPARE(procUri(*m), QStringLiteral("3dx_rpc:create"));
        QCOMPARE(callArgs(*m), (QJsonArray{QStringLiteral("3dconnexion:3dmouse"), QStringLiteral("0.3.11")}));
        m = parse("[3,\"id1\",{\"instance\":3773718827494}]");
        QVERIFY(m && m->type == MessageType::CallResult);
        m = parse("[3,\"id2\",false]"); // a result may be any JSON value, falsy ones included
        QVERIFY(m && m->fields.at(1).isBool());
        m = parse("[4,\"id3\",\"self:read#generic\",\"view.target unknown property\"]");
        QVERIFY(m && m->type == MessageType::CallError);
        m = parse("[5,\"3dconnexion:3dcontroller/3773718827494\"]");
        QVERIFY(m && m->type == MessageType::Subscribe);
        m = parse("[8,\"topic\",[2,\"c\",\"self:update\",\"\",\"hit.selectionOnly\",false]]");
        QVERIFY(m && m->type == MessageType::Event);
    }

    void rejectsWhatIsNotAWellFormedMessage()
    {
        QVERIFY(!parse("not json"));
        QVERIFY(!parse("{}"));                 // an object, not an array
        QVERIFY(!parse("[]"));                 // no type
        QVERIFY(!parse("[\"two\",\"x\"]"));     // the type must be a number
        QVERIFY(!parse("[99,\"x\"]"));         // unknown type
        QVERIFY(!parse("[1,\"only-a-prefix\"]"));   // Prefix needs prefix and uri
        QVERIFY(!parse("[2,\"id\"]"));         // Call needs a procedure
        QVERIFY(!parse("[3,\"id\"]"));         // CallResult needs a result
        QVERIFY(!parse("[4,\"id\",\"uri\"]")); // CallError needs a description
        QVERIFY(!parse("[5]"));                // Subscribe needs a topic
        QVERIFY(!parse("[1,5,6]"));         // Prefix fields must be strings
        QVERIFY(!parse(QByteArray()));
    }

    void serialisesWithTheTypeFirst()
    {
        const QByteArray w = serialize(welcome(QStringLiteral("fRG6E9mlnokuL4G2"), 1, QStringLiteral("kspacemouse")));
        QCOMPARE(QJsonDocument::fromJson(w).array(), (QJsonArray{0, QStringLiteral("fRG6E9mlnokuL4G2"), 1, QStringLiteral("kspacemouse")}));
        QCOMPARE(QJsonDocument::fromJson(serialize(callResult(QStringLiteral("i"), QJsonObject{{QStringLiteral("a"), 1}}))).array(),
                 (QJsonArray{3, QStringLiteral("i"), QJsonObject{{QStringLiteral("a"), 1}}}));
        QCOMPARE(QJsonDocument::fromJson(serialize(callError(QStringLiteral("i"), QStringLiteral("e#x"), QStringLiteral("nope")))).array(),
                 (QJsonArray{4, QStringLiteral("i"), QStringLiteral("e#x"), QStringLiteral("nope")}));
        // round trip
        const auto back = parse(serialize(call(QStringLiteral("c"), QStringLiteral("self:read"), QJsonArray{QStringLiteral(""), QStringLiteral("view.affine")})));
        QVERIFY(back);
        QCOMPARE(procUri(*back), QStringLiteral("self:read"));
        QCOMPARE(callArgs(*back).size(), 2);
    }

    // ---- session ----
    void greetsWithAWelcomeCarryingVersion1()
    {
        s->begin(QStringLiteral("kspacemouse test"));
        QCOMPARE(t->sent.size(), 1);
        const auto w = t->at(0);
        QCOMPARE(w.at(0).toInt(), 0);                         // Welcome
        QVERIFY(w.at(1).toString().size() >= 8);              // a session id
        QCOMPARE(w.at(2).toInt(), 1);                         // protocol version 1
        QCOMPARE(w.at(3).toString(), QStringLiteral("kspacemouse test"));
    }

    void sessionIdsDiffer()
    {
        FakeTransport t2;
        WampSession s2(&t2);
        s->begin({}); s2.begin({});
        QVERIFY(t->at(0).at(1).toString() != t2.at(0).at(1).toString());
    }

    void resolvesPrefixesTheClientDeclared()
    {
        t->inject("[1,\"3dx_rpc\",\"wss://127.51.68.120/3dconnexion#\"]");
        t->inject("[1,\"3dconnexion\",\"wss://127.51.68.120/3dconnexion\"]");
        QCOMPARE(s->resolve(QStringLiteral("3dx_rpc:create")), QStringLiteral("wss://127.51.68.120/3dconnexion#create"));
        QCOMPARE(s->resolve(QStringLiteral("3dconnexion:3dcontroller/7")), QStringLiteral("wss://127.51.68.120/3dconnexion3dcontroller/7"));
        QCOMPARE(s->resolve(QStringLiteral("unknown:thing")), QStringLiteral("unknown:thing")); // left alone, matches nothing
        QCOMPARE(s->resolve(QStringLiteral("no-colon")), QStringLiteral("no-colon"));
    }

    void callsGoToTheRegisteredHandlerAndTheResultComesBack()
    {
        QJsonArray seen;
        s->onCall(QStringLiteral("wss://x/3dconnexion#create"), [&](const QJsonArray &args) {
            seen = args;
            return CallOutcome::success(QJsonObject{{QStringLiteral("connexion"), QStringLiteral("m0")}});
        });
        t->inject("[1,\"3dx_rpc\",\"wss://x/3dconnexion#\"]");
        t->inject("[2,\"call-1\",\"3dx_rpc:create\",\"3dconnexion:3dmouse\",\"0.3.11\"]");
        QCOMPARE(seen, (QJsonArray{QStringLiteral("3dconnexion:3dmouse"), QStringLiteral("0.3.11")}));
        QCOMPARE(t->sent.size(), 1);
        QCOMPARE(t->at(0), (QJsonArray{3, QStringLiteral("call-1"), QJsonObject{{QStringLiteral("connexion"), QStringLiteral("m0")}}}));
    }

    void anUnknownProcedureIsAnErrorNotSilence()
    {
        t->inject("[1,\"p\",\"wss://x#\"]");
        t->inject("[2,\"call-9\",\"p:nothing-here\"]");
        QCOMPARE(t->sent.size(), 1);
        const auto e = t->at(0);
        QCOMPARE(e.at(0).toInt(), 4);
        QCOMPARE(e.at(1).toString(), QStringLiteral("call-9"));
        QCOMPARE(e.at(2).toString(), QStringLiteral("wamp.error.not_found"));
    }

    void aHandlerCanAnswerWithAnError()
    {
        s->onCall(QStringLiteral("wss://x#bad"), [](const QJsonArray &) { return CallOutcome::failure(QStringLiteral("x#denied"), QStringLiteral("no")); });
        t->inject("[1,\"p\",\"wss://x#\"]");
        t->inject("[2,\"c1\",\"p:bad\"]");
        QCOMPARE(t->at(0).at(0).toInt(), 4);
        QCOMPARE(t->at(0).at(2).toString(), QStringLiteral("x#denied"));
    }

    void subscribingInvokesTheHandlerWithTheResolvedTopic()
    {
        QString got;
        s->onSubscribe(QStringLiteral("wss://x/3dconnexion3dcontroller/c0"), [&](const QString &topic) { got = topic; });
        t->inject("[1,\"3dconnexion\",\"wss://x/3dconnexion\"]");
        t->inject("[5,\"3dconnexion:3dcontroller/c0\"]");
        QCOMPARE(got, QStringLiteral("wss://x/3dconnexion3dcontroller/c0"));
        t->inject("[5,\"3dconnexion:3dcontroller/other\"]"); // nobody listens: no crash, nothing sent
        QCOMPARE(t->sent.size(), 0);
    }

    // ---- the server calling the browser (wrapped in an Event on the controller's topic) ----
    void aServerCallIsSentAsAnEventWrappingACall()
    {
        s->rpc(QStringLiteral("wss://x/3dconnexion3dcontroller/c0"), QStringLiteral("self:read"), {QStringLiteral("view.affine")}, [](const RpcResult &) {});
        QCOMPARE(t->sent.size(), 1);
        const auto ev = t->at(0);
        QCOMPARE(ev.at(0).toInt(), 8);
        QCOMPARE(ev.at(1).toString(), QStringLiteral("wss://x/3dconnexion3dcontroller/c0"));
        const auto inner = ev.at(2).toArray();
        QCOMPARE(inner.at(0).toInt(), 2);                        // a Call
        QVERIFY(inner.at(1).toString().size() >= 8);             // with an id
        QCOMPARE(inner.at(2).toString(), QStringLiteral("self:read"));
        QCOMPARE(inner.at(3).toString(), QString());             // and an empty second slot, as the real proxy does
        QCOMPARE(inner.at(4).toString(), QStringLiteral("view.affine"));
    }

    void aPostedCallIsSentButNeverWaitedFor()
    {
        QSignalSpy bad(s, &WampSession::protocolError);
        s->setRpcTimeout(30);
        s->post(QStringLiteral("topic"), QStringLiteral("self:update"), {QStringLiteral("view.affine"), QJsonArray{1, 2}});
        QCOMPARE(t->sent.size(), 1);
        const auto inner = t->at(0).at(2).toArray();
        QCOMPARE(t->at(0).at(0).toInt(), 8);
        QCOMPARE(inner.at(0).toInt(), 2);
        QCOMPARE(inner.at(2).toString(), QStringLiteral("self:update"));
        QCOMPARE(inner.at(3).toString(), QString());
        QCOMPARE(inner.at(4).toString(), QStringLiteral("view.affine"));
        // a polite browser answers, a rude one does not; neither is an error and nothing times out into a failure
        t->inject(QJsonArray{3, inner.at(1).toString(), QJsonValue::Null});
        t->inject(QJsonArray{4, QStringLiteral("whatever"), QStringLiteral("e"), QStringLiteral("d")});
        QTest::qWait(80);
        QCOMPARE(bad.count(), 0);
        QCOMPARE(t->sent.size(), 1);
    }

    void postedCallsGetDistinctIds()
    {
        s->post(QStringLiteral("t"), QStringLiteral("self:update"), {QStringLiteral("a")});
        s->post(QStringLiteral("t"), QStringLiteral("self:update"), {QStringLiteral("b")});
        QVERIFY(t->at(0).at(2).toArray().at(1).toString() != t->at(1).at(2).toArray().at(1).toString());
    }

    void postingAfterTheConnectionClosedSendsNothing()
    {
        t->close();
        s->post(QStringLiteral("t"), QStringLiteral("self:update"), {QStringLiteral("a")});
        QCOMPARE(t->sent.size(), 0);
    }

    void theBrowsersResultCompletesTheCall()
    {
        std::optional<RpcResult> got;
        s->rpc(QStringLiteral("topic"), QStringLiteral("self:read"), {QStringLiteral("view.perspective")}, [&](const RpcResult &r) { got = r; });
        const QString id = t->at(0).at(2).toArray().at(1).toString();
        t->inject(QJsonArray{3, id, true});
        QVERIFY(got && got->ok);
        QCOMPARE(got->value, QJsonValue(true));
    }

    void theBrowsersErrorCompletesTheCallAsAFailure()
    {
        std::optional<RpcResult> got;
        s->rpc(QStringLiteral("topic"), QStringLiteral("self:read"), {QStringLiteral("view.target")}, [&](const RpcResult &r) { got = r; });
        const QString id = t->at(0).at(2).toArray().at(1).toString();
        t->inject(QJsonArray{4, id, QStringLiteral("self:read#generic"), QStringLiteral("view.target unknown property")});
        QVERIFY(got && !got->ok);
        QCOMPARE(got->errorUri, QStringLiteral("self:read#generic"));
        QCOMPARE(got->description, QStringLiteral("view.target unknown property"));
    }

    void answersMayArriveInAnyOrder()
    {
        QStringList order;
        s->rpc(QStringLiteral("t"), QStringLiteral("self:read"), {QStringLiteral("a")}, [&](const RpcResult &r) { order << QStringLiteral("a=%1").arg(r.value.toInt()); });
        s->rpc(QStringLiteral("t"), QStringLiteral("self:read"), {QStringLiteral("b")}, [&](const RpcResult &r) { order << QStringLiteral("b=%1").arg(r.value.toInt()); });
        const QString idA = t->at(0).at(2).toArray().at(1).toString(), idB = t->at(1).at(2).toArray().at(1).toString();
        QVERIFY(idA != idB);
        t->inject(QJsonArray{3, idB, 2});
        t->inject(QJsonArray{3, idA, 1});
        QCOMPARE(order, (QStringList{QStringLiteral("b=2"), QStringLiteral("a=1")}));
    }

    void aBrowserThatNeverAnswersTimesOut()
    {
        s->setRpcTimeout(40);
        std::optional<RpcResult> got;
        s->rpc(QStringLiteral("t"), QStringLiteral("self:read"), {QStringLiteral("a")}, [&](const RpcResult &r) { got = r; });
        QTRY_VERIFY_WITH_TIMEOUT(got.has_value(), 1000);
        QVERIFY(!got->ok);
        QCOMPARE(got->errorUri, QStringLiteral("timeout"));
    }

    void aLateAnswerAfterTheTimeoutIsIgnored()
    {
        s->setRpcTimeout(30);
        int calls = 0;
        s->rpc(QStringLiteral("t"), QStringLiteral("self:read"), {QStringLiteral("a")}, [&](const RpcResult &) { ++calls; });
        const QString id = t->at(0).at(2).toArray().at(1).toString();
        QTRY_COMPARE_WITH_TIMEOUT(calls, 1, 1000);
        t->inject(QJsonArray{3, id, 5});
        QCOMPARE(calls, 1); // not completed twice
    }

    void unrelatedOrBrokenMessagesNeverKillTheSession()
    {
        QSignalSpy bad(s, &WampSession::protocolError);
        t->inject("garbage");
        t->inject("[3,\"nobody-asked\",1]");        // a result for a call we never made
        t->inject("[4,\"nobody-asked\",\"e\",\"d\"]");
        t->inject("[99,\"x\"]");
        QVERIFY(bad.count() >= 2);                    // the malformed ones were reported
        // and the session still works afterwards
        s->onCall(QStringLiteral("wss://x#ping"), [](const QJsonArray &) { return CallOutcome::success(QStringLiteral("pong")); });
        t->inject("[1,\"p\",\"wss://x#\"]");
        t->inject("[2,\"c\",\"p:ping\"]");
        QCOMPARE(t->last().at(2).toString(), QStringLiteral("pong"));
    }

    void anAnswerToACallWeNeverMadeIsIgnoredQuietly()
    {
        QSignalSpy bad(s, &WampSession::protocolError);
        t->inject("[3,\"nobody-asked\",1]");
        t->inject("[4,\"nobody-asked\",\"e\",\"d\"]");
        QCOMPARE(bad.count(), 0); // well-formed, just late (it may have timed out): not an error
        QCOMPARE(t->sent.size(), 0);
    }

    void closedIsReportedOnlyOnce()
    {
        QSignalSpy closed(s, &WampSession::closed);
        t->close();
        t->close();
        QCOMPARE(closed.count(), 1);
    }

    void callingAfterTheConnectionClosedFailsImmediatelyInsteadOfHanging()
    {
        t->close();
        std::optional<RpcResult> got;
        s->rpc(QStringLiteral("t"), QStringLiteral("self:read"), {QStringLiteral("a")}, [&](const RpcResult &r) { got = r; });
        QTRY_VERIFY_WITH_TIMEOUT(got.has_value(), 500);
        QVERIFY(!got->ok);
        QCOMPARE(got->errorUri, QStringLiteral("closed"));
        QCOMPARE(t->sent.size(), 0); // nothing written to a closed connection
    }

    void closingTheTransportFailsWhatIsStillInFlight()
    {
        std::optional<RpcResult> got;
        s->rpc(QStringLiteral("t"), QStringLiteral("self:read"), {QStringLiteral("a")}, [&](const RpcResult &r) { got = r; });
        QSignalSpy closed(s, &WampSession::closed);
        t->close();
        QCOMPARE(closed.count(), 1);
        QVERIFY(got && !got->ok);
        QCOMPARE(got->errorUri, QStringLiteral("closed"));
    }
};

QTEST_GUILESS_MAIN(TstWamp)
#include "tst_wamp.moc"
