// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: BSD-3-Clause
#include "radialgeometry.h"

#include <algorithm>
#include <cmath>

namespace Radial {

static constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;

/// Degrees clockwise from North, 0 up to 360.
static double angleOf(double x, double y)
{
    double a = std::atan2(x, y) * kRadToDeg;
    if (a < 0) a += 360.0;
    return a;
}

Config sanitize(const Config &c)
{
    auto fix = [](double v, double lo, double hi, double none) { return std::isfinite(v) ? std::clamp(v, lo, hi) : none; };
    Config r;
    r.slots = c.slots == 4 ? 4 : 8;
    r.centerRadius = fix(c.centerRadius, 0.05, 0.5, 0.2);
    r.flickRadius = fix(c.flickRadius, r.centerRadius + 0.1, 1.5, std::max(0.9, r.centerRadius + 0.1));
    r.hysteresis = fix(c.hysteresis, 0.0, 0.5, 0.15);
    return r;
}

int sliceAt(double x, double y, int slots, double centerRadius)
{
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(centerRadius)) return -1;
    if (slots != 4 && slots != 8) return -1;
    if (std::hypot(x, y) < centerRadius) return -1;
    const double sector = 360.0 / slots;
    return int(std::floor((angleOf(x, y) + sector / 2) / sector)) % slots;
}

Result Selector::update(double x, double y)
{
    if (!std::isfinite(x) || !std::isfinite(y)) return {m_active, false};
    const double r = std::hypot(x, y);
    const double h = m_config.hysteresis;
    const double enterCentre = m_config.centerRadius * (1.0 - h), leaveCentre = m_config.centerRadius * (1.0 + h);

    if (m_active < 0) {
        if (r >= leaveCentre) m_active = sliceAt(x, y, m_config.slots, 0.0);
    } else if (r < enterCentre) {
        m_active = -1;
    } else {
        const double sector = 360.0 / m_config.slots;
        double d = std::fmod(std::abs(angleOf(x, y) - m_active * sector), 360.0);
        if (d > 180.0) d = 360.0 - d;
        if (d > sector / 2 * (1.0 + h)) m_active = sliceAt(x, y, m_config.slots, 0.0);
    }

    bool picked = false;
    if (m_active >= 0 && r >= m_config.flickRadius && !m_flicked) picked = m_flicked = true;
    else if (r < m_config.flickRadius * 0.85) m_flicked = false;
    return {m_active, picked};
}

void Selector::reset()
{
    m_active = -1;
    m_flicked = false;
}

} // namespace Radial
