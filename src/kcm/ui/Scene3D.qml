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
        objectName: "sceneCamera"
        position: view.navigator ? view.navigator.cameraPosition : Qt.vector3d(-4.5, 4.5, 4.5) // the isometric view a CAD program resets to
        clipNear: 1; clipFar: 400
        Component.onCompleted: view.aim()
        // Aim only once the camera has actually moved: lookAt works from the camera's current position, and
        // reacting to the navigator's signal could run before this binding had updated it.
        onPositionChanged: view.aim()
    }
    function aim() { camera.lookAt(Qt.vector3d(0, 0, 0)); syncView() }

    // The ground, seen at an angle like a slicer's bed. Its height follows from the camera and the room the
    // object has (ViewNavigator.floorY), so the object never cuts through it; it is big enough to reach the horizon.
    Model {
        objectName: "floorGrid"
        position: Qt.vector3d(0, view.navigator ? view.navigator.floorY : -12, 0)
        eulerRotation.x: 90 // the grid lies in the XY plane; lay it flat
        geometry: GridGeometry { horizontalLines: 121; verticalLines: 121; horizontalStep: 3.0; verticalStep: 3.0 }
        materials: DefaultMaterial { lighting: DefaultMaterial.NoLighting; diffuseColor: "#4a5057" }
    }

    DirectionalLight { eulerRotation: Qt.vector3d(-35, -35, 0); brightness: 1.1; ambientColor: "#303030" }
    DirectionalLight { eulerRotation: Qt.vector3d(20, 150, 0); brightness: 0.5 }

    component Arrow: Node {
        id: arrow
        property color color: "white"
        PrincipledMaterial { id: mat; baseColor: arrow.color; roughness: 0.35; metalness: 0.1 }
        // primitives are 100 units: a shaft 2 long from the cube's face, then a cone, reaching 3.4 from the centre
        Model { source: "#Cylinder"; materials: mat; position: Qt.vector3d(0, 2.0, 0); scale: Qt.vector3d(0.0013, 0.02, 0.0013) }
        Model { source: "#Cone"; materials: mat; position: Qt.vector3d(0, 3.2, 0); scale: Qt.vector3d(0.0036, 0.0035, 0.0036) }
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
        // CAD's axes, as in Onshape: X red (towards you, lower right), Y green (away, upper right), Z blue (up).
        Arrow { color: "#ed1515"; eulerRotation: Qt.vector3d(90, 0, 0) }   // X: scene +z
        Arrow { color: "#11d116"; eulerRotation: Qt.vector3d(0, 0, -90) }  // Y: scene +x
        Arrow { color: "#3daee9"; eulerRotation: Qt.vector3d(0, 0, 0) }    // Z: scene +y, up
        Node { id: tipX; position: Qt.vector3d(0, 0, 3.7) }
        Node { id: tipY; position: Qt.vector3d(3.7, 0, 0) }
        Node { id: tipZ; position: Qt.vector3d(0, 3.7, 0) }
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
