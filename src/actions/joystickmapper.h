// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <array>

/// Turns the puck's six axes into the six absolute axes of the virtual joystick. Pure maths, no Qt, no device.
///
/// spacenavd reports positions, about +-350 at full deflection (the puck's spring gives the centre), so going from
/// "relative" to "absolute" is only a scale. The joystick's range is the same +-350, so the default mapping copies
/// values; what the mapper adds is the axis assignment, invert, a dead zone and a response curve.
namespace Joystick {

constexpr int AxisCount = 6;
constexpr int Range = 350; ///< full deflection, both on the puck and on the joystick (ABS_* min is -Range, max +Range)

/// Index order of the puck as spacenavd's motion event gives it: x, y, z, rx, ry, rz. The joystick's outputs are in
/// the order of ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY, ABS_RZ.
using Axes = std::array<int, AxisCount>;

struct AxisConfig {
    int source = -1;        ///< which puck axis feeds this output (0-5), or -1 for none (the output stays at 0)
    bool invert = false;
    double deadZone = 0.0;  ///< 0..0.9, a fraction of full deflection; inside it the output is 0, past it the rest is rescaled to 0..1
    double curve = 1.0;     ///< 0.25..4: the exponent applied to the 0..1 deflection (1 linear, above 1 softer near the centre)
    bool operator==(const AxisConfig &o) const
    {
        return source == o.source && invert == o.invert && deadZone == o.deadZone && curve == o.curve;
    }
};

struct Config {
    std::array<AxisConfig, AxisCount> axes; ///< indexed by output axis
    Config()
    {
        for (int i = 0; i < AxisCount; ++i)
            axes[i].source = i; // the identity assignment: puck x to ABS_X, and so on
    }
    bool operator==(const Config &o) const { return axes == o.axes; }
};

/// The same, with everything pulled into range; anything that is not a number takes the default.
Config sanitize(const Config &c);

/// One output value, -Range..Range, for a puck reading. \a in is clamped to +-Range first.
int mapAxis(const AxisConfig &c, int in);

/// All six outputs for one motion event. \a config should have gone through sanitize().
Axes map(const Config &config, const Axes &puck);

} // namespace Joystick
