// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "commandtree.h"
#include "viewmath.h"
#include "wampsession.h"

#include <QHash>
#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <functional>
#include <optional>

/// Drives one web CAD connection from the 3D mouse: answers the handshake the 3Dconnexion web clients expect (create the
/// mouse, create the controller, subscribe, focus), then turns puck motion into view updates by reading the browser's
/// camera, moving it and writing it back. A fast puck and a slow browser are reconciled by coalescing: while a round
/// trip is in flight only the latest motion is kept.
class BridgeController : public QObject
{
    Q_OBJECT
public:
    explicit BridgeController(WampSession *session, QObject *parent = nullptr);

    /// Clients that may be driven, by the name they announce. Others are told nothing (and clientRefused fires once).
    void setAllowedClients(const QStringList &names) { m_allowed = names; }
    QStringList allowedClients() const { return m_allowed; }
    static QStringList defaultAllowedClients();

    /// spacenavd's axes (x right, y up, z towards the user) in the view maths' naming.
    static ViewMath::Motion fromDevice(int x, int y, int z, int rx, int ry, int rz);

    QString clientName() const { return m_clientName; }
    bool subscribed() const { return m_subscribed; }
    bool focused() const { return m_focused; }
    /// Created, subscribed, focused, an allowed client and the connection still open: motion will be sent.
    bool active() const;
    /// A round trip to the browser is under way.
    bool busy() const { return m_busy; }

    /// How the user wants the view to feel; takes effect from the next update.
    void setFeel(const ViewMath::Feel &feel) { m_feel = feel; }
    ViewMath::Feel feel() const { return m_feel; }
    /// The dead zone and curve applied to the puck before it moves the view (none by default); from the next update.
    void setResponse(const ViewMath::InputResponse &response) { m_response = response; }
    ViewMath::InputResponse response() const { return m_response; }
    /// Milliseconds from any steady clock; tests replace it.
    void setClock(std::function<double()> nowMs) { m_clock = std::move(nowMs); }

    /// How long the puck must stay at rest before the page is told the gesture is over (0: at once). A hand crossing the
    /// dead zone mid-gesture reports rest for a moment; ending and restarting the gesture each time made Onshape stutter.
    void setRestDelay(int ms) { m_restDelayMs = ms; }
    int restDelay() const { return m_restDelayMs; }

    /// The commands the page registered and which context it is in; changes announce themselves.
    const CommandTree &commandTree() const { return m_commands; }
    /// Which command each button runs for this page (looked up by the page's announced name and its active context).
    void setButtonBindings(const ButtonBindings &bindings) { m_bindings = bindings; }

    void motion(const ViewMath::Motion &m);
    void button(int id, bool pressed);

Q_SIGNALS:
    void clientRefused(const QString &name);
    void frameFailed(const QString &why);
    /// A round trip to the browser ended: how long it took (ms), how many puck reports it stood for, and whether it worked.
    void frameFinished(int ms, int events, bool ok);
    void stateChanged();
    void commandsChanged();

private:
    using Values = QHash<QString, QJsonValue>;
    /// Reads properties together. A property in \a optional that the page cannot answer is left out of the result instead of failing the read.
    void readMany(const QStringList &props, std::function<void(bool ok, const Values &, const QString &why)> done, const QStringList &optional = {});
    bool m_rotatable = true; ///< the page's own say on whether its view can rotate (when it says)
    void writeMany(const QList<std::pair<QString, QJsonValue>> &writes);
    /// The writes of one update, bracketed by a transaction so the page applies them together.
    void writeTransaction(const QList<std::pair<QString, QJsonValue>> &writes);
    void startMotion(const ViewMath::Motion &m);
    void reportRest();
    void requestRest();
    void sendRest();
    void startButton();
    void finish(bool ok, const QString &why);
    void runNext();
    void reportRefusal();
    CallOutcome onCreate(const QJsonArray &args);
    CallOutcome onUpdate(const QJsonArray &args);
    bool isKind(const QString &arg, const QString &kind) const;

    WampSession *m_session;
    QStringList m_allowed;
    QString m_clientName;
    bool m_mouseCreated = false, m_controllerCreated = false;
    bool m_subscribed = false, m_focused = false, m_closed = false;
    bool m_busy = false, m_moving = false, m_refusalReported = false;
    std::optional<ViewMath::Motion> m_pendingMotion;
    ViewMath::Layout m_layout = ViewMath::Layout::TranslationInRow; ///< how this page lays out its view matrix
    CommandTree m_commands;
    ButtonBindings m_bindings;
    QTimer m_restTimer;
    int m_restDelayMs = 250;
    bool m_restPending = false;
    int m_transactionId = 0;
    bool m_motionFrame = false; ///< the round trip under way is a motion frame, which will start the gesture
    ViewMath::Feel m_feel;
    ViewMath::InputResponse m_response;
    std::function<double()> m_clock;
    double m_lastUpdateMs = 0;
    QElapsedTimer m_frameClock;
    int m_eventsInFrame = 0, m_eventsWaiting = 0;
    bool m_pendingButton = false;
};
