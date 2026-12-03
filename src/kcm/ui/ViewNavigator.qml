// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Integrates the puck's deflection into the pose of a 3D object, the way a CAD view does: the puck's axes are
// the *screen's* axes (left/right, up/down, and push/pull as depth), whichever way the camera looks.
// Pure maths on built-in types so it can be tested without a renderer.
import QtQuick

QtObject {
    id: nav

    /// Six values in [-1, 1]: x, y, z, rx, ry, rz.
    property var motion: [0, 0, 0, 0, 0, 0]
    property real moveSpeed: 2.0        // scene units per second at full deflection (left/right, up/down)
    property real depthSpeedFactor: 2.5 // push/pull moves faster: depth has a lot more room
    property real turnSpeed: 120.0      // degrees per second at full deflection

    /// Room for the object, in the camera's own space: sideways and up/down, then away from / towards the camera.
    property real limit: 3.0
    property real depthFar: 14.0
    property real depthNear: 2.2
    /// How far the test object (arrows included) reaches from its centre.
    readonly property real objectRadius: 2.9

    /// Where the camera sits (it looks at the origin) and how far that is.
    readonly property vector3d cameraPosition: Qt.vector3d(2.1, 2.0, 5.4)
    readonly property real cameraDistance: Math.sqrt(2.1 * 2.1 + 2.0 * 2.0 + 5.4 * 5.4)
    /// The grid is a wall facing the camera, this far from it: beyond anywhere the object can reach.
    readonly property real backdropDistance: cameraDistance + depthFar + objectRadius + 1.5

    /// The camera's orientation in the world; the scene sets it once the camera is aimed. Identity = world axes.
    property quaternion viewRotation: Qt.quaternion(1, 0, 0, 0)

    property vector3d position: Qt.vector3d(0, 0, 0) // in the world
    property quaternion rotation: Qt.quaternion(1, 0, 0, 0)
    /// The same position as the camera sees it: right, up, towards the viewer.
    readonly property vector3d viewPosition: rotateVec(conj(viewRotation), position)

    function reset() {
        position = Qt.vector3d(0, 0, 0)
        rotation = Qt.quaternion(1, 0, 0, 0)
    }

    function conj(q) { return Qt.quaternion(q.scalar, -q.x, -q.y, -q.z) }

    /// Rotate vector v by the unit quaternion q.
    function rotateVec(q, v) {
        const tx = 2 * (q.y * v.z - q.z * v.y), ty = 2 * (q.z * v.x - q.x * v.z), tz = 2 * (q.x * v.y - q.y * v.x)
        return Qt.vector3d(v.x + q.scalar * tx + (q.y * tz - q.z * ty),
                           v.y + q.scalar * ty + (q.z * tx - q.x * tz),
                           v.z + q.scalar * tz + (q.x * ty - q.y * tx))
    }

    /// Advance by \a dt seconds. A hung UI delivers one huge dt; cap it so the object cannot jump.
    function step(dt) {
        dt = Math.min(Math.max(dt, 0), 0.1)
        const m = motion

        // Translation: the puck's axes are the camera's, so turn them into world axes first.
        const move = rotateVec(viewRotation, Qt.vector3d(m[0] * moveSpeed * dt, m[1] * moveSpeed * dt,
                                                         m[2] * moveSpeed * depthSpeedFactor * dt))
        const world = Qt.vector3d(position.x + move.x, position.y + move.y, position.z + move.z)
        // Limits are the camera's too: keep the object where it can be seen.
        const c = rotateVec(conj(viewRotation), world)
        position = rotateVec(viewRotation, Qt.vector3d(Math.max(-limit, Math.min(limit, c.x)),
                                                       Math.max(-limit, Math.min(limit, c.y)),
                                                       Math.max(-depthFar, Math.min(depthNear, c.z))))

        // Rotation: angular velocity about the camera's axes, as a world-space turn applied on the left.
        const w = rotateVec(viewRotation, Qt.vector3d(m[3], m[4], m[5]))
        const mag = Math.sqrt(w.x * w.x + w.y * w.y + w.z * w.z)
        if (mag < 1e-9) return
        const half = (mag * turnSpeed * dt * Math.PI / 180) / 2
        const s = Math.sin(half) / mag
        const dw = Math.cos(half), dx = w.x * s, dy = w.y * s, dz = w.z * s
        const q = rotation
        let rw = dw * q.scalar - dx * q.x - dy * q.y - dz * q.z
        let rx = dw * q.x + dx * q.scalar + dy * q.z - dz * q.y
        let ry = dw * q.y - dx * q.z + dy * q.scalar + dz * q.x
        let rz = dw * q.z + dx * q.y - dy * q.x + dz * q.scalar
        const n = Math.sqrt(rw * rw + rx * rx + ry * ry + rz * rz) // renormalise against drift
        rotation = Qt.quaternion(rw / n, rx / n, ry / n, rz / n)
    }
}
