// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// A test object to fly around with the puck: a cube with red/green/blue axis arrows so every
// rotation is unambiguous. Loaded lazily, so a missing Qt Quick 3D only costs this tab.
import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

View3D {
    id: view
    property var navigator
    clip: true // axis names must not draw outside the view
    property color background: "#232629"

    camera: camera

    environment: SceneEnvironment {
        clearColor: view.background
        backgroundMode: SceneEnvironment.Color
        antialiasingMode: SceneEnvironment.MSAA
        antialiasingQuality: SceneEnvironment.High
    }

    function syncView() {
        if (navigator) navigator.viewRotation = camera.rotation // push/pull, left/right and up/down follow the camera
    }
    onNavigatorChanged: syncView()

    PerspectiveCamera {
        id: camera
        position: view.navigator ? view.navigator.cameraPosition : Qt.vector3d(2.1, 2.0, 5.4) // off-axis, so all three arrows are visible at rest
        clipNear: 1; clipFar: 80
        Component.onCompleted: { lookAt(Qt.vector3d(0, 0, 0)); view.syncView() }

        // A grid wall that always faces the camera and lies beyond anywhere the object can go, so the cube is
        // never cut by it or drawn behind it (see ViewNavigator.backdropDistance).
        Model {
            objectName: "backdropGrid"
            position: Qt.vector3d(0, 0, -(view.navigator ? view.navigator.backdropDistance : 24))
            geometry: GridGeometry { horizontalLines: 25; verticalLines: 25; horizontalStep: 2.4; verticalStep: 2.4 }
            materials: DefaultMaterial { lighting: DefaultMaterial.NoLighting; diffuseColor: "#454b52" }
        }
    }
    DirectionalLight { eulerRotation: Qt.vector3d(-35, -35, 0); brightness: 1.1; ambientColor: "#303030" }
    DirectionalLight { eulerRotation: Qt.vector3d(20, 150, 0); brightness: 0.5 }

    component Arrow: Node {
        id: arrow
        property color color: "white"
        PrincipledMaterial { id: mat; baseColor: arrow.color; roughness: 0.35; metalness: 0.1 }
        Model { source: "#Cylinder"; materials: mat; position: Qt.vector3d(0, 1.55, 0); scale: Qt.vector3d(0.0013, 0.011, 0.0013) } // primitives are 100 units: 0.09 wide, 1.1 long
        Model { source: "#Cone"; materials: mat; position: Qt.vector3d(0, 2.35, 0); scale: Qt.vector3d(0.0036, 0.0035, 0.0036) }
    }

    Node {
        objectName: "testObject"
        position: view.navigator ? view.navigator.position : Qt.vector3d(0, 0, 0)
        rotation: view.navigator ? view.navigator.rotation : Qt.quaternion(1, 0, 0, 0)

        Model {
            source: "#Cube"
            scale: Qt.vector3d(0.02, 0.02, 0.02) // a 2-unit cube
            materials: PrincipledMaterial { baseColor: "#c8ccd0"; roughness: 0.5; metalness: 0.15 }
        }
        Arrow { color: "#ed1515"; eulerRotation: Qt.vector3d(0, 0, -90) }  // +X
        Arrow { color: "#11d116"; eulerRotation: Qt.vector3d(0, 0, 0) }    // +Y
        Arrow { color: "#3daee9"; eulerRotation: Qt.vector3d(90, 0, 0) }   // +Z (towards the viewer)
        Node { id: tipX; position: Qt.vector3d(2.9, 0, 0) }
        Node { id: tipY; position: Qt.vector3d(0, 2.9, 0) }
        Node { id: tipZ; position: Qt.vector3d(0, 0, 2.9) }
    }

    // Axis names follow the arrow tips (Qt Quick 3D has no 3D text, so they are 2D items).
    component AxisLabel: Text {
        required property Node tip
        property color tint: "white"
        property bool ready: false
        Component.onCompleted: Qt.callLater(() => ready = true) // the view has no camera until it is built
        readonly property point p: ready ? view.mapFrom3DScene(tip.scenePosition) : Qt.point(0, 0)
        visible: ready
        x: p.x - width / 2
        y: p.y - height / 2
        color: tint
        font.bold: true
        font.pixelSize: 16
        style: Text.Outline
        styleColor: "#232629"
    }
    AxisLabel { objectName: "axisLabelX"; text: "X"; tip: tipX; tint: "#ff6b6b" }
    AxisLabel { objectName: "axisLabelY"; text: "Y"; tip: tipY; tint: "#4be04f" }
    AxisLabel { objectName: "axisLabelZ"; text: "Z"; tip: tipZ; tint: "#5fc4f5" }
}
