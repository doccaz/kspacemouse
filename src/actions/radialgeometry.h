// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

/// Which slice of a radial (pie) menu a puck deflection points at. Pure maths, no Qt: the overlay and the daemon use it.
///
/// The picture is 3Dconnexion's: 4 or 8 slices numbered clockwise from North (0 is straight up), a dead circle in the
/// middle, and a flick past the rim that picks the slice without a click (from its decompiled code). Positions are
/// deflections normalised so that full deflection is 1, x to the right and y up the screen.
namespace Radial {

struct Config {
    int slots = 8;            ///< 4 or 8
    double centerRadius = 0.2; ///< inside this, nothing is selected (the driver: 21 of 105)
    double flickRadius = 0.9;  ///< reaching this picks the slice you are on (the driver: 105, the pointer's full travel)
    double hysteresis = 0.15;  ///< how far past a boundary (a fraction of a slice, or of the centre's size) before it counts
};

/// The same, with everything pulled into range; anything that is not a number takes the default.
Config sanitize(const Config &c);

/// The slice a position is in, or -1 for the centre, for anything that is not a number, and for a slot count other
/// than 4 or 8. A point exactly on the centre's edge is outside it. Slices are centred on the compass points: with 8,
/// slice 0 covers 22.5 degrees either side of North; with 4, 45 degrees (the diagonals divide them).
int sliceAt(double x, double y, int slots, double centerRadius);

struct Result {
    int active = -1;      ///< the highlighted slice, -1 for the centre
    bool picked = false;  ///< the flick just crossed the rim on \a active
};

/// Follows the puck while a menu is open. Keeps the slice you are on until you are clearly in another, so a hand that
/// wavers on a boundary does not flicker, and reports a flick once per trip out to the rim.
class Selector
{
public:
    explicit Selector(const Config &config = {}) : m_config(sanitize(config)) {}
    Result update(double x, double y);
    void reset();
    int active() const { return m_active; }
    const Config &config() const { return m_config; }

private:
    Config m_config;
    int m_active = -1;
    bool m_flicked = false;
};

} // namespace Radial
