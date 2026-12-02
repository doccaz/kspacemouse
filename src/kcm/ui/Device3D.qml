// SPDX-License-Identifier: GPL-3.0-or-later
// A 3D SpaceMouse built from primitives. The puck follows the real one, the ring shows the LED
// and the two buttons light while pressed.
import QtQuick
import QtQuick3D

View3D {
    id: view
    property var motion: [0, 0, 0, 0, 0, 0]
    property bool ledOn: true
    property var pressed: []
    property color background: "transparent"

    camera: camera

    environment: SceneEnvironment {
        clearColor: view.background
        backgroundMode: SceneEnvironment.Transparent
        antialiasingMode: SceneEnvironment.MSAA
        antialiasingQuality: SceneEnvironment.High
    }

    PerspectiveCamera { id: camera; position: Qt.vector3d(0, 0.5, 7.0); eulerRotation.x: -3; clipNear: 1; clipFar: 40 }
    DirectionalLight { eulerRotation: Qt.vector3d(-40, -25, 0); brightness: 1.6; ambientColor: "#505050" }
    DirectionalLight { eulerRotation: Qt.vector3d(15, 160, 0); brightness: 0.8 }
    DirectionalLight { eulerRotation: Qt.vector3d(-8, 70, 0); brightness: 0.9 } // side light so the hourglass reads


    DeviceShape { id: shape }

    // A solid of revolution approximated by thin stacked cylinders; radiusAt maps 0..1 (bottom to top) to a radius.
    component Lathe: Node {
        id: lathe
        property real y0: 0
        property real y1: 1
        property int slices: 12
        property var radiusAt: t => 1
        property Material material
        Repeater3D {
            model: lathe.slices
            delegate: Model {
                required property int index
                readonly property real h: (lathe.y1 - lathe.y0) / lathe.slices
                readonly property real r: lathe.radiusAt((index + 0.5) / lathe.slices)
                source: "#Cylinder"
                position: Qt.vector3d(0, lathe.y0 + h * (index + 0.5), 0)
                scale: Qt.vector3d(r / 50, h * 1.08 / 100, r / 50) // 8% overlap hides the seams
                materials: lathe.material
            }
        }
    }

    // Printed lettering, drawn by a 2D Text item used as a texture on a flat plane.
    component Decal: Model {
        id: decal
        property string text
        property real size: 0.5       // text height in scene units
        property real aspect: 6       // plane width / height
        source: "#Rectangle"
        scale: Qt.vector3d(size * aspect / 100, size / 100, 1)
        materials: DefaultMaterial {
            lighting: DefaultMaterial.NoLighting
            blendMode: DefaultMaterial.SourceOver
            diffuseMap: Texture {
                sourceItem: Item {
                    width: 64 * decal.aspect; height: 64
                    Text {
                        anchors.centerIn: parent
                        text: decal.text
                        color: "white"
                        font.pixelSize: 44
                        font.bold: true
                        font.letterSpacing: 1
                    }
                }
            }
        }
    }

    // Brushed-steel band: bulges outwards near the table
    Lathe {
        y0: shape.steelBottom; y1: shape.collarBottom; slices: 40
        radiusAt: t => shape.baseRadius(t)
        material: PrincipledMaterial { baseColor: "#a9aeb3"; metalness: 0.25; roughness: 0.4 }
    }
    // Glossy black collar the puck sits in; it tapers towards the top
    Lathe {
        y0: shape.collarBottom; y1: shape.puckBottom; slices: 16
        radiusAt: t => shape.collarRadius(t)
        material: PrincipledMaterial { baseColor: "#26292c"; metalness: 0.2; roughness: 0.2 }
    }
    // Blue LED ring around the puck's foot
    Model {
        source: "#Cylinder"
        position: Qt.vector3d(0, shape.puckBottom + 0.01, 0)
        scale: Qt.vector3d(0.03, 0.0005, 0.03)
        materials: PrincipledMaterial {
            baseColor: view.ledOn ? "#3daee9" : "#3a3f44"
            emissiveFactor: view.ledOn ? Qt.vector3d(0.24, 0.68, 0.91) : Qt.vector3d(0, 0, 0)
            lighting: view.ledOn ? PrincipledMaterial.NoLighting : PrincipledMaterial.FragmentLighting
        }
    }
    // Green status bar on the front edge of the steel
    Model {
        objectName: "statusLed"
        source: "#Cube"
        position: Qt.vector3d(0, shape.collarBottom - 0.1, shape.baseRadius(0.86) + 0.01)
        scale: Qt.vector3d(0.0035, 0.0006, 0.0004)
        materials: PrincipledMaterial {
            baseColor: "#3ddc6a"
            emissiveFactor: view.ledOn ? Qt.vector3d(0.2, 0.9, 0.35) : Qt.vector3d(0, 0, 0)
            lighting: view.ledOn ? PrincipledMaterial.NoLighting : PrincipledMaterial.FragmentLighting
        }
    }
    // "3Dconnexion" lettering on the front of the collar
    Decal {
        objectName: "logoDecal"
        text: "3Dconnexion"
        size: 0.36; aspect: 6
        position: Qt.vector3d(0, (shape.collarBottom + shape.puckBottom) / 2 - 0.05, shape.collarRadius(0.4) + 0.012)
        eulerRotation.x: -6 // follows the collar's slight taper
    }
    // The two buttons on the sides of the collar
    Repeater3D {
        model: 2
        delegate: Model {
            source: "#Sphere"
            position: Qt.vector3d(index === 0 ? -shape.collarRadius(0.8) : shape.collarRadius(0.8), shape.collarBottom + 0.5, 0.1)
            scale: Qt.vector3d(0.0045, 0.004, 0.009)
            materials: PrincipledMaterial {
                readonly property bool down: view.pressed.indexOf(index) >= 0
                baseColor: down ? "#3daee9" : "#202224"
                emissiveFactor: down ? Qt.vector3d(0.24, 0.68, 0.91) : Qt.vector3d(0, 0, 0)
                roughness: 0.25
            }
        }
    }

    // The puck: moves and tilts with the real one.
    Node {
        id: puck
        position: Qt.vector3d(view.motion[0] * 0.35, view.motion[1] * 0.3, view.motion[2] * 0.35)
        eulerRotation: Qt.vector3d(view.motion[3] * 22, view.motion[4] * 30, -view.motion[5] * 22)
        pivot: Qt.vector3d(0, shape.puckBottom, 0)
        Lathe { // hourglass neck
            y0: shape.puckBottom; y1: shape.lipY - 0.08; slices: 40
            radiusAt: t => shape.puckRadius(t)
            material: PrincipledMaterial { baseColor: "#34383c"; metalness: 0.1; roughness: 0.5 }
        }
        Model { // rounded rim
            source: "#Cylinder"
            position: Qt.vector3d(0, shape.lipY, 0)
            scale: Qt.vector3d(shape.lipRadius / 50, 0.002, shape.lipRadius / 50)
            materials: PrincipledMaterial { baseColor: "#2a2c2e"; metalness: 0.3; roughness: 0.3 }
        }
        Model { // glossy domed top: a flattened sphere whose lower half sits inside the rim
            objectName: "puckDome"
            source: "#Sphere"
            position: Qt.vector3d(0, shape.lipY + 0.05, 0)
            scale: Qt.vector3d(shape.domeRadius / 50, shape.domeRise / 50, shape.domeRadius / 50)
            materials: PrincipledMaterial { baseColor: "#0b0c0d"; metalness: 0.5; roughness: 0.05 }
        }
        Model { // white marker dot, so tilt and twist are easy to read
            objectName: "puckDot"
            source: "#Cylinder"
            position: Qt.vector3d(0, shape.lipY + 0.05 + shape.domeHeightAt(1.0) + 0.004, 1.0)
            scale: Qt.vector3d(0.0016, 0.0003, 0.0016)
            materials: PrincipledMaterial { baseColor: "white"; emissiveFactor: Qt.vector3d(1, 1, 1); lighting: PrincipledMaterial.NoLighting }
        }
        Decal { // "Bluetooth Edition", along the dome like the real one
            objectName: "editionDecal"
            text: "Bluetooth Edition"
            size: 0.17; aspect: 7
            position: Qt.vector3d(0.62, shape.lipY + 0.05 + shape.domeHeightAt(0.62) + 0.006, 0.1)
            eulerRotation: Qt.vector3d(-90, 0, 90)
        }
    }
}
