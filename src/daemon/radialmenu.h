// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "daemoncore.h"
#include "profileapplier.h"
#include "radialgeometry.h"

#include <QObject>
#include <QStringList>
#include <array>

/// The radial menu's behaviour, without any drawing: while it is open every other client is silenced (the user's
/// sensitivity is zeroed through the ProfileApplier, which puts it back however the menu ends) and the puck is read from
/// spacenavd's raw axis events instead, which keep flowing. Selection follows Radial::Selector.
///
/// Opening works like 3Dconnexion's own menu: tap to open; tap again to pick the lit slice (or cancel when none is lit);
/// a flick past the rim picks without a tap.
class RadialMenu : public QObject
{
    Q_OBJECT
public:
    /// Which raw device axes steer the pointer, and which way. Defaults: left/right and push/pull of the cap
    /// (pushing away is North; measured on a real SpaceMouse: pushing away is positive on raw 2). The raw numbering and signs are the device's, before spacenavd's own mapping.
    struct Axes {
        int xAxis = 0, yAxis = 2;
        int xSign = 1, ySign = 1;
        /// Raw units at full deflection, per axis. Measured on a SpaceMouse Wireless (hard pushes, 10 per direction):
        /// right 395, left 420, away 458, toward 450 at most, so sideways is the weaker axis. The scale is about 90% of a firm push,
        /// so reaching the rim does not take your hardest shove; anything past it is clamped to the rim.
        double xFullScale = 360.0, yFullScale = 400.0;
    };

    RadialMenu(DaemonCore *core, ProfileApplier *applier, QObject *parent = nullptr);

    void setConfig(const Radial::Config &config) { m_config = config; }
    void setAxes(const Axes &axes) { m_axes = axes; }
    /// How many slices to draw (4 or 8) and what to call them; used by the next open() (and by the overlay).
    void setLayout(int slots, const QStringList &labels)
    {
        m_config.slots = slots;
        m_labels = labels;
    }
    QStringList labels() const { return m_labels; }
    /// Whether pushing out to the rim picks the lit slice (the menu's own default; the action engine turns it off unless the action asks).
    void setFlick(bool on) { m_flick = on; }
    bool flick() const { return m_flick; }
    /// How long a menu may stay open without a decision; then it cancels itself.
    void setTimeout(int ms) { m_timeoutMs = ms; }

    bool isOpen() const { return m_open; }
    int active() const { return m_selector.active(); }
    Radial::Config config() const { return m_selector.config(); }

    void open();
    void close();  ///< end it with no choice and no signal besides closed()
    void toggle(); ///< open; or pick the lit slice; or cancel
    void cancel(); ///< end it with no choice, announcing cancelled() as well as closed()

Q_SIGNALS:
    void opened();
    void activeChanged(int slice);       ///< -1: the centre
    void pointerMoved(double x, double y); ///< normalised, x right and y up, for drawing the puck
    void picked(int slice);
    void cancelled();
    void closed();

private:
    void onRawAxis(int idx, int value);
    void pick(int slice);
    void end();

    DaemonCore *m_core;
    ProfileApplier *m_applier;
    Radial::Config m_config;
    QStringList m_labels;
    Radial::Selector m_selector;
    Axes m_axes;
    std::array<int, 6> m_raw{};
    int m_timeoutMs = 15000;
    bool m_flick = true;
    bool m_open = false;
};
