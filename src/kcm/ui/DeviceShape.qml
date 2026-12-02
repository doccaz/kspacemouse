// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Radius profiles of the 3D SpaceMouse model, as fractions t in [0, 1] from bottom to top.
// Kept free of Qt Quick 3D so the shapes can be tested without a renderer.
import QtQuick

QtObject {
    readonly property real puckFoot: 1.4   // where the puck meets the collar
    readonly property real puckWaist: 1.15 // the pinched middle you grip
    readonly property real puckTop: 1.35   // flare under the lip
    readonly property real waistAt: 0.55

    /// The puck is an hourglass: wide at the foot, narrow around the middle, flaring again at the top.
    function puckRadius(t) {
        t = Math.max(0, Math.min(1, t))
        if (t < waistAt) {
            const u = (waistAt - t) / waistAt
            return puckWaist + (puckFoot - puckWaist) * u * u
        }
        const u = (t - waistAt) / (1 - waistAt)
        return puckWaist + (puckTop - puckWaist) * u * u
    }

    readonly property real baseBottom: 1.98
    readonly property real baseTop: 1.8

    /// The steel band bulges: widest near the table, easing in towards the collar.
    function baseRadius(t) {
        t = Math.max(0, Math.min(1, t))
        return baseTop + (baseBottom - baseTop) * (1 - t * t)
    }

    /// The glossy black collar tapers upwards.
    function collarRadius(t) {
        t = Math.max(0, Math.min(1, t))
        return 1.82 - 0.22 * t
    }

    // Heights of the three stacked parts (steel, collar, puck), measured from photos of the real device.
    readonly property var heights: [0.7, 0.65, 1.3]
    function stackHeight(i) { return heights[i] }
    readonly property real steelBottom: -0.9
    readonly property real collarBottom: steelBottom + heights[0]
    readonly property real puckBottom: collarBottom + heights[1]
    readonly property real lipY: puckBottom + heights[2] + 0.08

    readonly property real lipRadius: 1.45
    readonly property real domeRadius: 1.3
    readonly property real domeRise: 0.16

    /// Height of the glossy top above the lip at distance r from the axis: a flattened spherical cap.
    function domeHeightAt(r) {
        const x = Math.min(Math.abs(r) / domeRadius, 1)
        return domeRise * Math.sqrt(1 - x * x)
    }
}
