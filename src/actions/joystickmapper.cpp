// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: BSD-3-Clause
#include "joystickmapper.h"

#include <algorithm>
#include <cmath>

namespace Joystick {

namespace {
double clampOr(double v, double lo, double hi, double fallback)
{
    return std::isnan(v) ? fallback : std::clamp(v, lo, hi);
}
} // namespace

Config sanitize(const Config &c)
{
    Config out;
    for (int i = 0; i < AxisCount; ++i) {
        const AxisConfig &a = c.axes[i];
        AxisConfig &o = out.axes[i];
        o.source = (a.source >= 0 && a.source < AxisCount) ? a.source : -1;
        o.invert = a.invert;
        o.deadZone = clampOr(a.deadZone, 0.0, 0.9, 0.0);
        o.curve = clampOr(a.curve, 0.25, 4.0, 1.0);
    }
    return out;
}

int mapAxis(const AxisConfig &c, int in)
{
    const double n = std::clamp(in, -Range, Range) / double(Range); // -1..1
    const double m = std::fabs(n);
    if (m <= c.deadZone)
        return 0;
    const double rescaled = (m - c.deadZone) / (1.0 - c.deadZone); // 0..1, continuous at the dead zone's edge
    double v = std::pow(rescaled, c.curve);
    if ((n < 0) != c.invert)
        v = -v;
    return int(std::lround(v * Range));
}

Axes map(const Config &config, const Axes &puck)
{
    Axes out{};
    for (int i = 0; i < AxisCount; ++i) {
        const AxisConfig &a = config.axes[i];
        if (a.source >= 0 && a.source < AxisCount)
            out[i] = mapAxis(a, puck[a.source]);
    }
    return out;
}

} // namespace Joystick
