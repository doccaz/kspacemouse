// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "viewmath.h"
#include "wampsession.h"

#include <QHash>
#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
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
    /// Milliseconds from any steady clock; tests replace it.
    void setClock(std::function<double()> nowMs) { m_clock = std::move(nowMs); }

    void motion(const ViewMath::Motion &m);
    void button(int id, bool pressed);

Q_SIGNALS:
    void clientRefused(const QString &name);
    void frameFailed(const QString &why);
    /// A round trip to the browser ended: how long it took (ms), how many puck reports it stood for, and whether it worked.
    void frameFinished(int ms, int events, bool ok);
    void stateChanged();

private:
    using Values = QHash<QString, QJsonValue>;
    void readMany(const QStringList &props, std::function<void(bool ok, const Values &, const QString &why)> done);
    void writeMany(const QList<std::pair<QString, QJsonValue>> &writes);
    void startMotion(const ViewMath::Motion &m);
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
    ViewMath::Feel m_feel;
    std::function<double()> m_clock;
    double m_lastUpdateMs = 0;
    QElapsedTimer m_frameClock;
    int m_eventsInFrame = 0, m_eventsWaiting = 0;
    bool m_pendingButton = false;
};
