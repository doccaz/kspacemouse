// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Integrates the puck's deflection into the pose of a 3D object, the way a CAD view does.
// Pure maths on built-in types so it can be tested without a renderer.
import QtQuick

QtObject {
    id: nav

    /// Six values in [-1, 1]: x, y, z, rx, ry, rz.
    property var motion: [0, 0, 0, 0, 0, 0]
    property real moveSpeed: 2.0   // scene units per second at full deflection
    property real turnSpeed: 120.0 // degrees per second at full deflection
    property real limit: 3.0       // the object is kept within +-limit on each axis
    /// How far the test object (arrows included) reaches from its centre.
    readonly property real objectRadius: 2.9
    /// Height of the floor grid: below anywhere the object can sink to, so it never cuts through it.
    readonly property real floorY: -(limit + objectRadius + 0.3)
    property vector3d position: Qt.vector3d(0, 0, 0)
    property quaternion rotation: Qt.quaternion(1, 0, 0, 0)

    function reset() {
        position = Qt.vector3d(0, 0, 0)
        rotation = Qt.quaternion(1, 0, 0, 0)
    }

    function clamp(v) { return Math.max(-limit, Math.min(limit, v)) }

    /// Advance by \a dt seconds. A hung UI delivers one huge dt; cap it so the object cannot jump.
    function step(dt) {
        dt = Math.min(Math.max(dt, 0), 0.1)
        const m = motion
        position = Qt.vector3d(clamp(position.x + m[0] * moveSpeed * dt),
                               clamp(position.y + m[1] * moveSpeed * dt),
                               clamp(position.z + m[2] * moveSpeed * dt))

        // Angular velocity in view space -> small rotation, applied on the left of the current one.
        const wx = m[3], wy = m[4], wz = m[5]
        const mag = Math.sqrt(wx * wx + wy * wy + wz * wz)
        if (mag < 1e-9) return
        const half = (mag * turnSpeed * dt * Math.PI / 180) / 2
        const s = Math.sin(half) / mag
        const dw = Math.cos(half), dx = wx * s, dy = wy * s, dz = wz * s
        const q = rotation
        let w = dw * q.scalar - dx * q.x - dy * q.y - dz * q.z
        let x = dw * q.x + dx * q.scalar + dy * q.z - dz * q.y
        let y = dw * q.y - dx * q.z + dy * q.scalar + dz * q.x
        let z = dw * q.z + dx * q.y - dy * q.x + dz * q.scalar
        const n = Math.sqrt(w * w + x * x + y * y + z * z) // renormalise against drift
        rotation = Qt.quaternion(w / n, x / n, y / n, z / n)
    }
}
