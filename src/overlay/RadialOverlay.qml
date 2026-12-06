// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
import QtQuick
import QtQuick.Shapes

// The pie menu. Everything it shows is pushed in by RadialOverlay: how many slices, their labels, which one is lit, and
// where the puck is (x right, y up, full deflection 1).
Item {
    id: root
    objectName: "radialRoot"
    width: 360
    height: 360

    property int slotCount: 8
    property var labels: []
    property int active: -1
    property real px: 0
    property real py: 0

    readonly property real radius: width / 2 - 6
    readonly property real centerFraction: 0.2
    readonly property real step: 360 / slotCount

    SystemPalette { id: pal }

    // The disc behind everything, so the menu reads on any wallpaper.
    Rectangle {
        anchors.fill: parent
        anchors.margins: 2
        radius: width / 2
        color: Qt.rgba(pal.window.r, pal.window.g, pal.window.b, 0.82)
        border.color: Qt.rgba(pal.text.r, pal.text.g, pal.text.b, 0.25)
    }

    Repeater {
        model: root.slotCount
        Shape {
            id: wedge
            required property int index
            objectName: "wedge" + index
            readonly property bool lit: index === root.active
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeWidth: 1
                strokeColor: Qt.rgba(pal.text.r, pal.text.g, pal.text.b, 0.25)
                fillColor: wedge.lit ? pal.highlight : "transparent"
                // Angles here run clockwise from 3 o'clock; slice 0 is centred on North (-90).
                startX: root.width / 2
                startY: root.height / 2
                PathAngleArc {
                    centerX: root.width / 2
                    centerY: root.height / 2
                    radiusX: root.radius
                    radiusY: root.radius
                    startAngle: -90 + wedge.index * root.step - root.step / 2
                    sweepAngle: root.step
                }
                PathLine { x: root.width / 2; y: root.height / 2 }
            }
        }
    }

    Repeater {
        model: root.slotCount
        Text {
            required property int index
            objectName: "label" + index
            readonly property real a: (index * root.step - 90) * Math.PI / 180
            readonly property real r: root.radius * 0.64
            x: root.width / 2 + Math.cos(a) * r - width / 2
            y: root.height / 2 + Math.sin(a) * r - height / 2
            width: root.radius * 0.5
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: index < root.labels.length ? root.labels[index] : ""
            color: index === root.active ? pal.highlightedText : pal.windowText
            font.pointSize: 11
            font.bold: index === root.active
        }
    }

    // The dead circle in the middle, and the puck inside it.
    Rectangle {
        objectName: "centre"
        anchors.centerIn: parent
        width: root.radius * 2 * root.centerFraction
        height: width
        radius: width / 2
        color: Qt.rgba(pal.window.r, pal.window.g, pal.window.b, 0.9)
        border.color: Qt.rgba(pal.text.r, pal.text.g, pal.text.b, 0.4)
    }
    Rectangle {
        objectName: "puck"
        width: 16
        height: 16
        radius: 8
        color: pal.highlightedText
        border.width: 2
        border.color: pal.highlight
        // full deflection puts the dot's edge on the rim, not its centre (it would stick out of the menu)
        x: root.width / 2 + root.px * (root.radius - width / 2) - width / 2
        y: root.height / 2 - root.py * (root.radius - height / 2) - height / 2
    }
}
