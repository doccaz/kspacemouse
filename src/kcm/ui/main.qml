// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM

KCM.SimpleKCM {
    id: root

    readonly property var model: kcm.settings

    /// Bar that grows from the centre towards either side for a value in [-1, 1].
    component AxisBar: Rectangle {
        id: track
        property real value: 0
        implicitHeight: Kirigami.Units.gridUnit
        color: Kirigami.Theme.alternateBackgroundColor
        border.color: Kirigami.Theme.disabledTextColor
        radius: height / 2
        Rectangle {
            height: parent.height
            radius: height / 2
            color: Kirigami.Theme.highlightColor
            x: track.value >= 0 ? track.width / 2 : track.width / 2 + track.value * track.width / 2
            width: Math.abs(track.value) * track.width / 2
        }
        Rectangle { width: 1; height: parent.height; x: parent.width / 2; color: Kirigami.Theme.disabledTextColor }
    }

    /// Spin box showing a real number with two decimals (SpinBox itself is integer-only).
    component RealSpinBox: QQC2.SpinBox {
        property real realValue: 1
        signal realModified(real v)
        from: 10; to: 400; stepSize: 5; editable: true
        value: Math.round(realValue * 100)
        textFromValue: function (v) { return (v / 100).toFixed(2) }
        valueFromText: function (t) { return Math.round(parseFloat(t.replace(",", ".")) * 100) || 100 }
        onValueModified: realModified(value / 100)
    }
    readonly property var axisNames: [
        i18n("Move left / right"), i18n("Move up / down"), i18n("Push / pull"),
        i18n("Tilt forward / back"), i18n("Twist"), i18n("Tilt left / right")
    ]
    // Order must match SpnavConfig::ButtonAction / spacenavd's BNACT_* enum.
    readonly property var actionNames: [
        i18n("No action"), i18n("Reset sensitivity"), i18n("Increase sensitivity"),
        i18n("Decrease sensitivity"), i18n("Disable rotation"), i18n("Disable translation")
    ]

    Connections {
        target: root.model
        function onAvailableChanged() {
            // A load attempted before spacenavd was reachable must not leave a stale error behind.
            if (root.model.available) errorMessage.visible = false
        }
        function onFinished(ok, message) {
            if (!ok && !root.model.available) {
                // The "spacenavd is not running" banner already says so.
            } else if (!ok) {
                errorMessage.text = message
                errorMessage.visible = true
            } else {
                errorMessage.visible = false
            }
        }
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: !root.model.available
            type: Kirigami.MessageType.Warning
            text: i18n("The spacenavd service is not running, so no settings can be read or changed. Start it with: systemctl enable --now spacenavd")
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: root.model.available && !root.model.hasDevice
            type: Kirigami.MessageType.Information
            text: i18n("No 3D mouse is connected. Settings below apply to the daemon and will be used once a device is plugged in.")
        }
        Kirigami.InlineMessage {
            id: errorMessage
            objectName: "errorMessage"
            Layout.fillWidth: true
            visible: false
            type: Kirigami.MessageType.Error
            showCloseButton: true
        }

        Kirigami.Heading {
            level: 2
            visible: root.model.hasDevice
            text: root.model.deviceName
        }

        QQC2.TabBar {
            objectName: "tabs"
            id: tabs
            Layout.fillWidth: true
            QQC2.TabButton { text: i18n("Test") }
            QQC2.TabButton { text: i18n("Motion") }
            QQC2.TabButton { text: i18n("Buttons") }
            QQC2.TabButton { text: i18n("Device") }
        }

        StackLayout {
            Layout.fillWidth: true
            currentIndex: tabs.currentIndex

            // ---- Test page ------------------------------------------------------------
            ColumnLayout {
                spacing: Kirigami.Units.smallSpacing
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: i18n("Move the puck and press the buttons to check that the device responds as expected.")
                }
                Repeater {
                    model: 6
                    delegate: RowLayout {
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.largeSpacing
                        QQC2.Label {
                            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                            text: root.axisNames[index]
                        }
                        AxisBar {
                            Layout.fillWidth: true
                            value: root.model.motion[index]
                        }
                    }
                }
                Kirigami.Separator { Layout.fillWidth: true }
                RowLayout {
                    spacing: Kirigami.Units.smallSpacing
                    QQC2.Label { text: i18n("Buttons:") }
                    Repeater {
                        model: root.model.numButtons
                        delegate: Rectangle {
                            readonly property bool down: root.model.pressedButtons.indexOf(index) >= 0
                            width: Kirigami.Units.gridUnit * 2
                            height: width
                            radius: width / 2
                            color: down ? Kirigami.Theme.highlightColor : Kirigami.Theme.alternateBackgroundColor
                            border.color: Kirigami.Theme.disabledTextColor
                            QQC2.Label {
                                anchors.centerIn: parent
                                text: index + 1
                                color: parent.down ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                            }
                        }
                    }
                }
            }

            // ---- Motion page ----------------------------------------------------------
            ColumnLayout {
                id: motionPage
                spacing: Kirigami.Units.smallSpacing
                readonly property int wName: Kirigami.Units.gridUnit * 8
                readonly property int wBar: Kirigami.Units.gridUnit * 6
                readonly property int wInvert: Kirigami.Units.gridUnit * 4
                readonly property int wSens: Kirigami.Units.gridUnit * 12
                readonly property int wMap: Kirigami.Units.gridUnit * 8
                readonly property int wDead: Kirigami.Units.gridUnit * 7
                function allDeadzonesEqual() {
                    const d = root.model.deadzone
                    return d.every(v => v === d[0])
                }
                property bool globalDz: allDeadzonesEqual()
                Connections {
                    target: root.model
                    function onLoadedChanged() { motionPage.globalDz = motionPage.allDeadzonesEqual() }
                }

                RowLayout {
                    spacing: Kirigami.Units.largeSpacing
                    QQC2.Label { text: i18n("Sensitivity:") }
                    QQC2.Slider {
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 12
                        from: 0.1; to: 4.0; stepSize: 0.05
                        value: root.model.sensitivity
                        onMoved: root.model.sensitivity = value
                    }
                    RealSpinBox {
                        objectName: "overallSensitivity"
                        realValue: root.model.sensitivity
                        onRealModified: v => root.model.sensitivity = v
                    }
                    Item { Layout.fillWidth: true }
                    QQC2.CheckBox {
                        objectName: "swapYZ"
                        text: i18n("Swap Y and Z")
                        checked: root.model.swapYZ
                        onToggled: root.model.swapYZ = checked
                    }
                    QQC2.CheckBox {
                        objectName: "globalDeadzone"
                        text: i18n("Global dead zone")
                        checked: motionPage.globalDz
                        onToggled: {
                            motionPage.globalDz = checked
                            if (checked) root.model.setAllDeadzones(root.model.deadzone[0])
                        }
                    }
                    QQC2.SpinBox {
                        objectName: "globalDeadzoneValue"
                        enabled: motionPage.globalDz
                        from: 0; to: 100
                        value: root.model.deadzone[0]
                        onValueModified: root.model.setAllDeadzones(value)
                    }
                }

                RowLayout {
                    spacing: Kirigami.Units.largeSpacing
                    QQC2.Label { Layout.preferredWidth: motionPage.wName; text: i18n("Axis"); font.bold: true }
                    QQC2.Label { Layout.preferredWidth: motionPage.wBar; text: i18n("Live"); font.bold: true }
                    QQC2.Label { Layout.preferredWidth: motionPage.wInvert; text: i18n("Invert"); font.bold: true }
                    QQC2.Label { Layout.preferredWidth: motionPage.wSens; text: i18n("Sensitivity"); font.bold: true }
                    QQC2.Label { Layout.preferredWidth: motionPage.wMap; text: i18n("Device axis"); font.bold: true }
                    QQC2.Label { Layout.preferredWidth: motionPage.wDead; text: i18n("Dead zone"); font.bold: true }
                }
                Repeater {
                    objectName: "axisRows"
                    model: 6
                    delegate: ColumnLayout {
                        id: axisRow
                        spacing: Kirigami.Units.smallSpacing
                        Kirigami.Heading {
                            visible: index === 0 || index === 3
                            level: 4
                            text: index === 0 ? i18n("Translation") : i18n("Rotation")
                        }
                        RowLayout {
                            spacing: Kirigami.Units.largeSpacing
                            QQC2.Label { Layout.preferredWidth: motionPage.wName; text: root.axisNames[index] }
                            AxisBar {
                                Layout.preferredWidth: motionPage.wBar
                                value: root.model.motion[index]
                            }
                            QQC2.CheckBox {
                                objectName: "invert" + index
                                Layout.preferredWidth: motionPage.wInvert
                                checked: root.model.inverted[index]
                                onToggled: root.model.setInvertedAt(index, checked)
                            }
                            RowLayout {
                                Layout.preferredWidth: motionPage.wSens
                                QQC2.Slider {
                                    Layout.fillWidth: true
                                    from: 0.1; to: 4.0; stepSize: 0.05
                                    value: root.model.axisSensitivity[index]
                                    onMoved: root.model.setAxisSensitivityAt(index, value)
                                }
                                RealSpinBox {
                                    objectName: "axisSens" + index
                                    realValue: root.model.axisSensitivity[index]
                                    onRealModified: v => root.model.setAxisSensitivityAt(index, v)
                                }
                            }
                            QQC2.ComboBox {
                                objectName: "axisMap" + index
                                Layout.preferredWidth: motionPage.wMap
                                model: root.axisNames
                                currentIndex: root.model.axisMap[index]
                                onActivated: i => root.model.setAxisMapAt(index, i)
                            }
                            QQC2.SpinBox {
                                objectName: "deadzone" + index
                                Layout.preferredWidth: motionPage.wDead
                                enabled: !motionPage.globalDz
                                from: 0; to: 100
                                value: root.model.deadzone[index]
                                onValueModified: root.model.setDeadzoneAt(index, value)
                            }
                        }
                    }
                }
            }

            // ---- Buttons page ---------------------------------------------------------
            ColumnLayout {
                spacing: Kirigami.Units.smallSpacing
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: i18n("Choose what each button does. Press a button on the device to highlight its row.")
                }
                Kirigami.PlaceholderMessage {
                    Layout.fillWidth: true
                    visible: root.model.buttonCount === 0
                    text: i18n("No buttons to configure")
                    explanation: i18n("Connect a 3D mouse to configure its buttons.")
                }
                ColumnLayout {
                    visible: root.model.buttonCount > 0
                    spacing: Kirigami.Units.smallSpacing
                    readonly property int wButton: Kirigami.Units.gridUnit * 7
                    readonly property int wMap: Kirigami.Units.gridUnit * 8
                    readonly property int wAction: Kirigami.Units.gridUnit * 12
                    RowLayout {
                        spacing: Kirigami.Units.largeSpacing
                        QQC2.Label { Layout.preferredWidth: parent.parent.wButton; text: i18n("Button"); font.bold: true }
                        QQC2.Label { Layout.preferredWidth: parent.parent.wMap; text: i18n("Acts as button"); font.bold: true }
                        QQC2.Label { Layout.preferredWidth: parent.parent.wAction; text: i18n("Built-in action"); font.bold: true }
                        QQC2.Label { Layout.fillWidth: true; text: i18n("Key to send"); font.bold: true }
                    }
                    Repeater {
                        objectName: "buttonRows"
                        model: root.model.buttonCount
                        delegate: RowLayout {
                            id: buttonRow
                            required property int index
                            readonly property bool down: root.model.pressedButtons.indexOf(index) >= 0
                            spacing: Kirigami.Units.largeSpacing
                            RowLayout {
                                Layout.preferredWidth: parent.parent.wButton
                                Rectangle {
                                    implicitWidth: Kirigami.Units.gridUnit; implicitHeight: implicitWidth
                                    radius: width / 2
                                    color: buttonRow.down ? Kirigami.Theme.highlightColor : Kirigami.Theme.alternateBackgroundColor
                                    border.color: Kirigami.Theme.disabledTextColor
                                }
                                QQC2.Label { text: i18n("Button %1", buttonRow.index + 1) }
                            }
                            QQC2.SpinBox {
                                Layout.preferredWidth: parent.parent.wMap
                                from: 1; to: root.model.buttonCount
                                value: root.model.buttonMap[buttonRow.index] + 1
                                onValueModified: root.model.setButtonMapAt(buttonRow.index, value - 1)
                            }
                            QQC2.ComboBox {
                                Layout.preferredWidth: parent.parent.wAction
                                model: root.actionNames
                                currentIndex: root.model.buttonAction[buttonRow.index]
                                onActivated: root.model.setButtonActionAt(buttonRow.index, currentIndex)
                            }
                            QQC2.TextField {
                                id: keyField
                                Layout.fillWidth: true
                                placeholderText: i18n("None")
                                text: root.model.keysymName(root.model.keyMap[buttonRow.index])
                                readonly property bool valid: text === "" || root.model.keysymFromName(text) !== 0
                                color: valid ? Kirigami.Theme.textColor : Kirigami.Theme.negativeTextColor
                                onEditingFinished: {
                                    if (valid) {
                                        root.model.setKeyMapAt(buttonRow.index, text === "" ? 0 : root.model.keysymFromName(text))
                                    } else {
                                        text = Qt.binding(() => root.model.keysymName(root.model.keyMap[buttonRow.index]))
                                    }
                                }
                            }
                        }
                    }
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    Layout.maximumWidth: Kirigami.Units.gridUnit * 35
                    wrapMode: Text.WordWrap
                    opacity: 0.7
                    text: i18n("Key names are X11 key symbols such as F1, space, Return or Escape. Sending keys is done by spacenavd's keyboard emulation and works only if it was built and configured for it.")
                }
            }

            // ---- Device page ----------------------------------------------------------
            Kirigami.FormLayout {
                QQC2.ComboBox {
                    Kirigami.FormData.label: i18n("LED:")
                    model: [i18n("Off"), i18n("On"), i18n("Automatic (on while in use)")]
                    currentIndex: root.model.led
                    onActivated: root.model.led = currentIndex
                }
                QQC2.CheckBox {
                    Kirigami.FormData.label: i18n("Device access:")
                    text: i18n("Grab the device exclusively")
                    checked: root.model.grab
                    onToggled: root.model.grab = checked
                }
                QQC2.Label {
                    Layout.maximumWidth: Kirigami.Units.gridUnit * 25
                    wrapMode: Text.WordWrap
                    opacity: 0.7
                    text: i18n("Exclusive access keeps the puck from also moving the mouse pointer or scrolling windows through the kernel's generic input handling.")
                }
            }
        }
    }
}
