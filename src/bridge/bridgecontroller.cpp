// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "bridgecontroller.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QPointer>
#include <memory>

Q_LOGGING_CATEGORY(commandsLog, "kspacemouse.bridge.commands")

namespace {
const QString kBase = QStringLiteral("wss://127.51.68.120/3dconnexion");
const QString kMouseId = QStringLiteral("mouse0");
const QString kControllerId = QStringLiteral("controller0");
// The topic the browser subscribed to, in the prefixed form the real 3Dconnexion proxy uses.
const QString kTopicCurie = QStringLiteral("3dconnexion:3dcontroller/controller0");
} // namespace

QStringList BridgeController::defaultAllowedClients()
{
    return {QStringLiteral("Onshape"), QStringLiteral("WebThreeJS Sample"), QStringLiteral("DRIFT//LOCK")};
}

ViewMath::Motion BridgeController::fromDevice(int x, int y, int z, int rx, int ry, int rz)
{
    // The web CAD's "y" is push/pull and its "z" is lift, the other way round from the device.
    return ViewMath::Motion{double(x), double(z), double(y), double(rx), double(ry), double(rz)};
}

BridgeController::BridgeController(WampSession *session, QObject *parent) : QObject(parent), m_session(session), m_allowed(defaultAllowedClients())
{
    m_clock = [] {
        static QElapsedTimer t = [] { QElapsedTimer x; x.start(); return x; }();
        return double(t.nsecsElapsed()) / 1e6;
    };
    m_restTimer.setSingleShot(true);
    connect(&m_restTimer, &QTimer::timeout, this, &BridgeController::requestRest);
    session->onCall(kBase + QStringLiteral("#create"), [this](const QJsonArray &a) { return onCreate(a); });
    session->onCall(kBase + QStringLiteral("#update"), [this](const QJsonArray &a) { return onUpdate(a); });
    connect(session, &WampSession::closed, this, [this] {
        m_closed = true;
        m_busy = false;
        m_pendingMotion.reset();
        m_pendingButton = false;
        m_restPending = false;
        m_motionFrame = false;
        m_restTimer.stop();
        Q_EMIT stateChanged();
    });
}

bool BridgeController::active() const
{
    return !m_closed && m_controllerCreated && m_subscribed && m_focused && m_allowed.contains(m_clientName);
}

bool BridgeController::isKind(const QString &arg, const QString &kind) const
{
    return arg == QStringLiteral("3dconnexion:") + kind || m_session->resolve(arg) == kBase + kind;
}

CallOutcome BridgeController::onCreate(const QJsonArray &args)
{
    const QString kind = args.isEmpty() ? QString() : args.at(0).toString();
    if (isKind(kind, QStringLiteral("3dmouse"))) {
        m_mouseCreated = true;
        return CallOutcome::success(QJsonObject{{QStringLiteral("connexion"), kMouseId}});
    }
    if (isKind(kind, QStringLiteral("3dcontroller"))) {
        if (!m_mouseCreated || args.size() < 3 || args.at(1).toString() != kMouseId || !args.at(2).isObject())
            return CallOutcome::failure(QStringLiteral("wamp.error.bad_request"), tr("A controller needs the mouse created first and its metadata"));
        if (m_controllerCreated) return CallOutcome::failure(QStringLiteral("wamp.error.bad_request"), tr("This connection already has a controller"));
        m_controllerCreated = true;
        const QJsonObject meta = args.at(2).toObject();
        m_clientName = meta.value(QStringLiteral("name")).toString();
        // Some pages say how their matrices are laid out; what the matrices themselves show later still wins.
        if (meta.value(QStringLiteral("rowMajorOrder")).isBool())
            m_layout = meta.value(QStringLiteral("rowMajorOrder")).toBool() ? ViewMath::Layout::TranslationInColumn : ViewMath::Layout::TranslationInRow;
        m_session->onSubscribe(kBase + QStringLiteral("3dcontroller/") + kControllerId, [this](const QString &) {
            m_subscribed = true;
            Q_EMIT stateChanged();
        });
        Q_EMIT stateChanged();
        return CallOutcome::success(QJsonObject{{QStringLiteral("instance"), kControllerId}});
    }
    return CallOutcome::failure(QStringLiteral("wamp.error.bad_request"), tr("Cannot create %1").arg(kind));
}

CallOutcome BridgeController::onUpdate(const QJsonArray &args)
{
    // [controller topic, {focus: bool, commands: {...}, ...}]. Only focus matters for now.
    if (args.size() >= 2 && args.at(1).isObject()) {
        if (args.at(1).toObject().contains(QStringLiteral("commands"))) {
            const QJsonObject commands = args.at(1).toObject().value(QStringLiteral("commands")).toObject();
            qCDebug(commandsLog, "commands: %s", QJsonDocument(commands).toJson(QJsonDocument::Compact).constData());
            if (m_commands.apply(commands)) Q_EMIT commandsChanged();
        }
        const QJsonValue focus = args.at(1).toObject().value(QStringLiteral("focus"));
        if (focus.isBool() && focus.toBool() != m_focused) {
            m_focused = focus.toBool();
            if (!m_focused) {
                m_pendingMotion.reset(); // do not queue up work for a window nobody is looking at
                m_pendingButton = false;
            }
            Q_EMIT stateChanged();
        }
    }
    return CallOutcome::success(QJsonObject());
}

void BridgeController::reportRefusal()
{
    if (m_refusalReported || m_closed || !m_controllerCreated || !m_subscribed || !m_focused) return;
    m_refusalReported = true;
    Q_EMIT clientRefused(m_clientName);
}

void BridgeController::motion(const ViewMath::Motion &m)
{
    if (!active()) {
        if (m_controllerCreated && !m_allowed.contains(m_clientName)) reportRefusal();
        return;
    }
    const bool atRest = m.x == 0 && m.y == 0 && m.z == 0 && m.pitch == 0 && m.yaw == 0 && m.roll == 0;
    if (atRest) {
        reportRest();
        return;
    }
    m_restTimer.stop(); // the gesture goes on
    m_restPending = false;
    if (m_busy) {
        m_pendingMotion = m; // the latest wins: the puck reports a position, not a delta to be summed
        ++m_eventsWaiting;
        return;
    }
    m_eventsWaiting = 1;
    startMotion(m);
}

void BridgeController::button(int id, bool pressed)
{
    if (!pressed) return;
    if (!active()) {
        if (m_controllerCreated && !m_allowed.contains(m_clientName)) reportRefusal();
        return;
    }
    // A button the user tied to one of the page's commands runs that command; any other keeps resetting the view.
    if (const auto binding = m_bindings.get(m_clientName, m_commands.activeSet(), id)) {
        if (const Command *cmd = m_commands.find(binding->category, binding->baseId))
            m_session->post(kTopicCurie, QStringLiteral("self:update"), {QStringLiteral("commands.activeCommand"), cmd->id});
        return; // and if the command is no longer on offer, do nothing rather than something else
    }
    if (m_busy) {
        m_pendingButton = true;
        return;
    }
    startButton();
}

void BridgeController::readMany(const QStringList &props, std::function<void(bool, const Values &, const QString &)> done, const QStringList &optional)
{
    struct State {
        Values values;
        int outstanding = 0;
        bool finished = false;
        std::function<void(bool, const Values &, const QString &)> done;
    };
    auto st = std::make_shared<State>();
    st->outstanding = props.size();
    st->done = std::move(done);
    QPointer<BridgeController> self(this);
    for (const QString &prop : props) {
        const bool mayFail = optional.contains(prop);
        m_session->rpc(kTopicCurie, QStringLiteral("self:read"), {prop}, [st, prop, self, mayFail](const RpcResult &r) {
            if (st->finished || !self) return;
            if (!r.ok && mayFail && r.errorUri != QStringLiteral("closed")) {
                if (--st->outstanding == 0) {
                    st->finished = true;
                    st->done(true, st->values, {});
                }
                return;
            }
            if (!r.ok) {
                st->finished = true;
                st->done(false, {}, r.errorUri == QStringLiteral("closed") ? QStringLiteral("closed") : QStringLiteral("%1: %2").arg(prop, r.description));
                return;
            }
            st->values.insert(prop, r.value);
            if (--st->outstanding == 0) {
                st->finished = true;
                st->done(true, st->values, {});
            }
        });
    }
}

void BridgeController::writeMany(const QList<std::pair<QString, QJsonValue>> &writes)
{
    // Not waited for: some pages apply an update and never answer it, which would stall every frame for the timeout.
    // The next frame is paced by its reads, which every page does answer, and the connection keeps the order.
    for (const auto &w : writes) m_session->post(kTopicCurie, QStringLiteral("self:update"), {w.first, w.second});
}

void BridgeController::writeTransaction(const QList<std::pair<QString, QJsonValue>> &writes)
{
    // 3Dconnexion's own driver wraps every update like this: "transaction" set to a fresh non-zero id, the changes, then 0.
    // Without it a page applies (and may redraw for) each property on its own. Pages that do not know the property
    // answer with an error, which nobody waits for.
    QList<std::pair<QString, QJsonValue>> all;
    all.append({QStringLiteral("transaction"), ++m_transactionId});
    all.append(writes);
    all.append({QStringLiteral("transaction"), 0});
    writeMany(all);
}

void BridgeController::startMotion(const ViewMath::Motion &m)
{
    using namespace ViewMath;
    m_frameClock.start();
    m_eventsInFrame = m_eventsWaiting;
    m_eventsWaiting = 0;
    m_busy = true;
    m_motionFrame = true;
    // Time since the previous update of this gesture; a gesture's first update is a normal one, not "since last Tuesday".
    const double now = m_clock();
    const double dt = m_moving ? (now - m_lastUpdateMs) / 1000.0 : 1.0 / 60.0;
    m_lastUpdateMs = now;
    QPointer<BridgeController> self(this);
    readMany({QStringLiteral("model.extents"), QStringLiteral("view.perspective"), QStringLiteral("view.affine"), QStringLiteral("view.rotatable")},
             [this, self, m, dt](bool ok, const Values &v, const QString &why) {
                 if (!self) return;
                 if (!ok) return finish(false, why);
                 // A page that says its view cannot rotate (a 2D-style view) is only panned and zoomed; one that says
                 // nothing, or something odd, is treated as able to rotate.
                 const QJsonValue rot = v.value(QStringLiteral("view.rotatable"));
                 m_rotatable = !rot.isBool() || rot.toBool();
                 const auto model = extentsFromJson(v.value(QStringLiteral("model.extents")));
                 const auto view = matFromJson(v.value(QStringLiteral("view.affine")));
                 if (!model || !view || !v.value(QStringLiteral("view.perspective")).isBool()) return finish(false, tr("The browser sent a view we cannot use"));
                 const bool perspective = v.value(QStringLiteral("view.perspective")).toBool();
                 // Pages differ in how they lay the matrix out; the translation gives it away. When it cannot,
                 // keep what we learned before.
                 const Layout seen = detectLayout(*view);
                 if (seen != Layout::Unknown) m_layout = seen;

                 Motion step = applyResponse(m, m_response); // before the zoom reads it too, so a dead zone silences that as well
                 if (!m_rotatable) step.pitch = step.yaw = step.roll = 0;
                 auto send = [this, self, m = step, dt, model = *model, view = *view, layout = m_layout, feel = m_feel](const std::optional<Extents> &visible) {
                     if (!self) return;
                     if (!m_moving) writeMany({{QStringLiteral("motion"), true}});
                     m_moving = true;
                     QList<std::pair<QString, QJsonValue>> writes;
                     // An orthographic view zooms by its extents; leave them alone when nothing was pushed or pulled
                     const double zoom = zoomAmount(m.y, dt, feel);
                     if (visible && zoom != 0) writes.append({QStringLiteral("view.extents"), extentsToJson(zoomExtentsBy(*visible, zoom))});
                     writes.append({QStringLiteral("view.affine"), matToJson(navigate(view, shapeMotion(m, model, dt, feel), model, layout))});
                     writeTransaction(writes);
                     finish(true, {});
                 };
                 if (perspective) return send(std::nullopt);
                 readMany({QStringLiteral("view.extents")}, [this, self, send](bool ok, const Values &ev, const QString &why) {
                     if (!self) return;
                     const auto visible = ok ? extentsFromJson(ev.value(QStringLiteral("view.extents"))) : std::nullopt;
                     if (!visible) return finish(false, ok ? tr("The browser sent view extents we cannot use") : why);
                     send(visible);
                 });
             },
             {QStringLiteral("view.rotatable")});
}

void BridgeController::reportRest()
{
    m_pendingMotion.reset(); // a move queued behind the frame in flight is stale now that the hand has let go
    if (!m_moving && !m_motionFrame) return;
    if (m_restDelayMs <= 0) requestRest();
    else m_restTimer.start(m_restDelayMs);
}

void BridgeController::requestRest()
{
    if ((!m_moving && !m_motionFrame) || !active()) return;
    if (m_busy) {
        m_restPending = true; // after the frame under way, so the page sees its last move first
        return;
    }
    sendRest();
}

void BridgeController::sendRest()
{
    m_restPending = false;
    m_moving = false;
    writeMany({{QStringLiteral("motion"), false}});
}

void BridgeController::startButton()
{
    using namespace ViewMath;
    m_frameClock.start();
    m_eventsInFrame = 0;
    m_busy = true;
    QPointer<BridgeController> self(this);
    readMany({QStringLiteral("model.extents"), QStringLiteral("views.front")}, [this, self](bool ok, const Values &v, const QString &why) {
        if (!self) return;
        if (!ok) return finish(false, why);
        const auto model = extentsFromJson(v.value(QStringLiteral("model.extents")));
        const auto front = matFromJson(v.value(QStringLiteral("views.front")));
        if (!model || !front) return finish(false, tr("The browser sent a view we cannot use"));
        writeTransaction({{QStringLiteral("view.affine"), matToJson(*front)}, {QStringLiteral("view.extents"), extentsToJson(framedExtents(*model))}});
        finish(true, {});
    });
}

void BridgeController::finish(bool ok, const QString &why)
{
    m_busy = false;
    m_motionFrame = false;
    if (why != QStringLiteral("closed") && !m_closed && m_frameClock.isValid()) Q_EMIT frameFinished(int(m_frameClock.elapsed()), m_eventsInFrame, ok);
    if (why == QStringLiteral("closed") || m_closed) {
        m_pendingMotion.reset();
        m_pendingButton = false;
        return;
    }
    if (!ok) Q_EMIT frameFailed(why);
    if (m_restPending && !m_pendingMotion) {
        if (active() && m_moving) sendRest();
        m_restPending = false;
    }
    runNext();
}

void BridgeController::runNext()
{
    if (!active()) {
        m_pendingMotion.reset();
        m_pendingButton = false;
        return;
    }
    if (m_pendingButton) {
        m_pendingButton = false;
        startButton();
        return;
    }
    if (m_pendingMotion) {
        const ViewMath::Motion next = *m_pendingMotion;
        m_pendingMotion.reset();
        startMotion(next);
    }
}
