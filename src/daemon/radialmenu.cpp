// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "radialmenu.h"

#include <cmath>

RadialMenu::RadialMenu(DaemonCore *core, ProfileApplier *applier, QObject *parent) : QObject(parent), m_core(core), m_applier(applier)
{
    connect(core->client(), &SpnavClient::rawAxis, this, &RadialMenu::onRawAxis);
    connect(core, &DaemonCore::connectedChanged, this, [this](bool up) { if (!up) cancel(); });
    // The applier's own limit ends the mute if nobody does; the menu follows it down.
    connect(applier, &ProfileApplier::mutedChanged, this, [this](bool muted) { if (!muted) cancel(); });
}

void RadialMenu::open()
{
    if (m_open) return;
    m_selector = Radial::Selector(m_config);
    m_raw.fill(0);
    m_open = true;
    m_applier->setMuted(true, m_timeoutMs);
    m_core->client()->setRawAxisEnabled(true);
    Q_EMIT opened();
}

void RadialMenu::end()
{
    if (!m_open) return;
    m_open = false;
    m_core->client()->setRawAxisEnabled(false);
    m_applier->setMuted(false);
    Q_EMIT closed();
}

void RadialMenu::close() { end(); }

void RadialMenu::cancel()
{
    if (!m_open) return;
    end();
    Q_EMIT cancelled();
}

void RadialMenu::pick(int slice)
{
    if (!m_open) return;
    end();
    Q_EMIT picked(slice);
}

void RadialMenu::toggle()
{
    if (!m_open) open();
    else if (m_selector.active() >= 0) pick(m_selector.active());
    else cancel();
}

void RadialMenu::onRawAxis(int idx, int value)
{
    if (!m_open || idx < 0 || idx >= int(m_raw.size())) return;
    m_raw[size_t(idx)] = value;
    auto at = [this](int axis) { return axis >= 0 && axis < int(m_raw.size()) ? double(m_raw[size_t(axis)]) : 0.0; };
    double x = m_axes.xSign * at(m_axes.xAxis) / m_axes.xFullScale;
    double y = m_axes.ySign * at(m_axes.yAxis) / m_axes.yFullScale;
    // A hard push can read past "full" (more so on some axes than others); keep the pointer on the disc, same direction.
    if (const double r = std::hypot(x, y); r > 1.0) { x /= r; y /= r; }
    const int before = m_selector.active();
    const Radial::Result r = m_selector.update(x, y);
    Q_EMIT pointerMoved(x, y);
    if (r.active != before) Q_EMIT activeChanged(r.active);
    if (r.picked && m_flick) pick(r.active);
}
