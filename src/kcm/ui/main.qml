// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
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

    function bindDevice(item) {
        item.motion = Qt.binding(() => root.model.motion)
        item.ledOn = Qt.binding(() => root.model.hasDevice && root.model.led !== 0)
        item.pressed = Qt.binding(() => root.model.pressedButtons)
    }

    /// Stylised SpaceMouse: base, puck, LED glow and one dot per button that lights while pressed.
    component DeviceImage: Item {
        id: dev
        property bool ledOn: false
        property int buttons: 0
        property var pressed: []
        Rectangle { // base
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            width: parent.width; height: parent.height * 0.42
            radius: height / 2
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.lighter(Kirigami.Theme.disabledTextColor, 1.3) }
                GradientStop { position: 1; color: Kirigami.Theme.disabledTextColor }
            }
        }
        Rectangle { // LED ring
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height * 0.52
            width: parent.width * 0.5; height: Kirigami.Units.smallSpacing
            radius: height / 2
            color: dev.ledOn ? "#3daee9" : Kirigami.Theme.alternateBackgroundColor
            Rectangle {
                visible: dev.ledOn
                anchors.centerIn: parent
                width: parent.width * 1.3; height: parent.height * 3
                radius: height / 2; color: "#3daee9"; opacity: 0.25
            }
        }
        Rectangle { // puck
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height * 0.06
            width: parent.width * 0.42; height: parent.height * 0.52
            radius: width / 2
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.lighter(Kirigami.Theme.textColor, 2.2) }
                GradientStop { position: 1; color: Qt.darker(Kirigami.Theme.textColor, 1.2) }
            }
            opacity: 0.85
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height * 0.7
            spacing: Kirigami.Units.smallSpacing
            Repeater {
                model: Math.min(dev.buttons, 8)
                delegate: Rectangle {
                    width: Kirigami.Units.gridUnit * 0.8; height: width; radius: width / 2
                    color: dev.pressed.indexOf(index) >= 0 ? Kirigami.Theme.highlightColor : Kirigami.Theme.backgroundColor
                    border.color: Kirigami.Theme.textColor
                }
            }
        }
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
    readonly property var ledNames: [i18n("Off"), i18n("On"), i18n("Automatic (on while in use)")]
    // Order must match SpnavConfig::ButtonAction / spacenavd's BNACT_* enum.
    readonly property var actionNames: [
        i18n("No action"), i18n("Reset sensitivity"), i18n("Increase sensitivity"),
        i18n("Decrease sensitivity"), i18n("Disable rotation"), i18n("Disable translation")
    ]

    Component.onCompleted: tabs.currentIndex = kcm.startTab

    ViewNavigator {
        id: navigator
        objectName: "viewNavigator"
        motion: root.model.motion
    }
    Timer {
        // Drives the 3D test object only while its tab is visible.
        objectName: "navigatorTimer"
        property double last: 0
        interval: 16; repeat: true
        running: tabs.currentIndex === 2
        onRunningChanged: last = Date.now()
        onTriggered: { const now = Date.now(); navigator.step((now - last) / 1000); last = now }
    }

    Connections {
        target: root.model
        function onLoadedChanged() {
            // The host's first load() can fail just before the connection comes up; the failure is
            // announced afterwards, so a successful load has to clear it.
            if (root.model.loaded) errorMessage.visible = false
        }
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
        id: content
        spacing: Kirigami.Units.largeSpacing

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: !root.model.available
            type: Kirigami.MessageType.Warning
            text: i18n("The spacenavd service is not running, so no settings can be read or changed. Start it with: systemctl enable --now spacenavd")
            actions: [
                Kirigami.Action {
                    objectName: "copySpacenavdCommand"
                    icon.name: "edit-copy-symbolic"
                    text: i18n("Copy command")
                    onTriggered: spacenavdClip.copyText("systemctl enable --now spacenavd")
                }
            ]
        }
        TextEdit {
            id: spacenavdClip
            visible: false
            function copyText(t) { text = t; selectAll(); copy() }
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
            QQC2.TabButton { text: i18n("Overview") }
            QQC2.TabButton { text: i18n("Test") }
            QQC2.TabButton { text: i18n("3D View") }
            QQC2.TabButton { text: i18n("Motion") }
            QQC2.TabButton { text: i18n("Buttons") }
            QQC2.TabButton { text: i18n("Profiles") }
            QQC2.TabButton { text: i18n("Device") }
            QQC2.TabButton { text: i18n("Bridge") }
            QQC2.TabButton { text: i18n("Actions") }
            QQC2.TabButton { text: i18n("Gamepad") }
        }

        StackLayout {
            Layout.fillWidth: true
            currentIndex: tabs.currentIndex

            // ---- Overview page --------------------------------------------------------
            OverviewPage {
                objectName: "overviewPage"
                daemon: kcm.daemon
                model: root.model
                version: kcm.version
                onOpenTab: index => tabs.currentIndex = index
            }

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

            // ---- 3D view page ---------------------------------------------------------
            ColumnLayout {
                id: view3dPage
                objectName: "view3dPage"
                // Use whatever height the window offers (minus the heading, tabs, text and button row).
                readonly property real viewHeight: Math.max(Kirigami.Units.gridUnit * 16, root.height - Kirigami.Units.gridUnit * 14)
                spacing: Kirigami.Units.smallSpacing
                QQC2.Label {
                    Layout.fillWidth: true
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                    wrapMode: Text.WordWrap
                    text: i18n("Fly the test object with the puck, as a CAD program would: slide the puck to move it across the screen, push and pull to send it further away or bring it closer, tilt and twist to turn it. If something moves the wrong way, flip it with Invert on the Motion tab.")
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.largeSpacing
                    Loader {
                        id: sceneLoader
                        objectName: "sceneLoader"
                        Layout.fillWidth: true
                        Layout.preferredHeight: view3dPage.viewHeight
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 14
                        active: tabs.currentIndex === 2
                        source: "Scene3D.qml"
                        onLoaded: item.navigator = navigator
                        QQC2.Label {
                            objectName: "scene3dFallback"
                            anchors.centerIn: parent
                            visible: sceneLoader.status === Loader.Error
                            horizontalAlignment: Text.AlignHCenter
                            text: i18n("The 3D view needs Qt Quick 3D, which is not available.\nThe other tabs work without it.")
                        }
                    }
                    Loader {
                        id: miniDevice
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                        Layout.preferredHeight: view3dPage.viewHeight
                        active: tabs.currentIndex === 2
                        source: "Device3D.qml"
                        onLoaded: bindDevice(item)
                    }
                }
                RowLayout {
                    QQC2.Label { text: i18n("Camera:") }
                    QQC2.ComboBox {
                        id: cameraCombo
                        objectName: "cameraCombo"
                        readonly property var views: ["isometric", "front", "back", "left", "right", "top", "bottom"]
                        model: [i18n("Isometric"), i18n("Front"), i18n("Back"), i18n("Left"), i18n("Right"), i18n("Top"), i18n("Bottom")]
                        currentIndex: views.indexOf(navigator.cameraView)
                        onActivated: index => { navigator.cameraView = views[index]; navigator.reset() } // the object back in sight
                    }
                    QQC2.Button {
                        objectName: "resetViewButton"
                        icon.name: "view-restore"
                        text: i18n("Reset View")
                        onClicked: navigator.reset()
                    }
                    QQC2.Label {
                        opacity: 0.7
                        text: i18n("Right %1, up %2, closer %3", navigator.viewPosition.x.toFixed(1), navigator.viewPosition.y.toFixed(1), navigator.viewPosition.z.toFixed(1))
                    }
                }
            }

            // ---- Motion page ----------------------------------------------------------
            ColumnLayout {
                id: motionPage
                objectName: "motionPage"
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

                Flow {
                    Layout.fillWidth: true
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 10 // wraps instead of widening the page
                    spacing: Kirigami.Units.largeSpacing
                    QQC2.Label { text: i18n("Sensitivity:"); anchors.verticalCenter: undefined }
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
                    RowLayout { // the checkbox and its value wrap together
                        spacing: Kirigami.Units.smallSpacing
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
                }

                Repeater {
                    objectName: "axisRows"
                    model: 6
                    delegate: ColumnLayout {
                        id: axisRow
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.smallSpacing
                        Kirigami.Heading {
                            visible: index === 0 || index === 3
                            level: 4
                            text: index === 0 ? i18n("Translation") : i18n("Rotation")
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Kirigami.Units.largeSpacing
                            QQC2.Label { Layout.preferredWidth: motionPage.wName; font.bold: true; text: root.axisNames[index] }
                            AxisBar {
                                Layout.fillWidth: true
                                Layout.minimumWidth: Kirigami.Units.gridUnit * 4
                                value: root.model.motion[index]
                            }
                            QQC2.CheckBox {
                                objectName: "invert" + index
                                text: i18n("Invert")
                                checked: root.model.inverted[index]
                                onToggled: root.model.setInvertedAt(index, checked)
                            }
                            QQC2.Label { text: i18n("Drives") }
                            QQC2.ComboBox {
                                objectName: "axisMap" + index
                                Layout.preferredWidth: motionPage.wMap
                                model: root.axisNames
                                currentIndex: root.model.axisMap[index]
                                onActivated: i => root.model.setAxisMapAt(index, i)
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.leftMargin: Kirigami.Units.gridUnit
                            spacing: Kirigami.Units.smallSpacing
                            QQC2.Label { text: i18n("Sensitivity") }
                            QQC2.Slider {
                                Layout.fillWidth: true
                                Layout.minimumWidth: Kirigami.Units.gridUnit * 4
                                from: 0.1; to: 4.0; stepSize: 0.05
                                value: root.model.axisSensitivity[index]
                                onMoved: root.model.setAxisSensitivityAt(index, value)
                            }
                            RealSpinBox {
                                objectName: "axisSens" + index
                                realValue: root.model.axisSensitivity[index]
                                onRealModified: v => root.model.setAxisSensitivityAt(index, v)
                            }
                            QQC2.Label { text: i18n("Dead zone") }
                            QQC2.SpinBox {
                                objectName: "deadzone" + index
                                enabled: !motionPage.globalDz
                                from: 0; to: 100
                                value: root.model.deadzone[index]
                                onValueModified: root.model.setDeadzoneAt(index, value)
                            }
                        }
                        Kirigami.Separator { Layout.fillWidth: true; visible: index !== 2 && index !== 5; opacity: 0.5 }
                    }
                }
            }

            // ---- Buttons page ---------------------------------------------------------
            ColumnLayout {
                objectName: "buttonsPage"
                spacing: Kirigami.Units.smallSpacing
                QQC2.Label {
                    Layout.fillWidth: true
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 10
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
                    readonly property int wButton: Kirigami.Units.gridUnit * 5
                    readonly property int wMap: Kirigami.Units.gridUnit * 5.5
                    readonly property int wAction: Kirigami.Units.gridUnit * 9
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
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 10 // wraps; must not widen the page
                    Layout.maximumWidth: Kirigami.Units.gridUnit * 35
                    wrapMode: Text.WordWrap
                    opacity: 0.7
                    text: i18n("Key names are X11 key symbols such as F1, space, Return or Escape. Sending keys is done by spacenavd's keyboard emulation and works only if it was built and configured for it.")
                }
            }

            // ---- Profiles page --------------------------------------------------------
            ProfilesPage {
                objectName: "profilesPage"
                profiles: kcm.profiles
                daemon: kcm.daemon
                buttonCount: root.model.numButtons > 0 ? root.model.numButtons : 2
            }

            // ---- Device page ----------------------------------------------------------
            ColumnLayout {
                id: devicePage
                objectName: "devicePage"
                spacing: Kirigami.Units.largeSpacing

                RowLayout {
                    spacing: Kirigami.Units.gridUnit
                    Loader {
                        id: deviceLoader
                        objectName: "deviceLoader"
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 12
                        Layout.preferredHeight: Kirigami.Units.gridUnit * 9
                        active: tabs.currentIndex === 6
                        source: "Device3D.qml"
                        onLoaded: bindDevice(item)
                        DeviceImage { // no Qt Quick 3D: fall back to the flat drawing
                            anchors.fill: parent
                            visible: deviceLoader.status === Loader.Error
                            ledOn: root.model.hasDevice && root.model.led !== 0
                            buttons: root.model.numButtons
                            pressed: root.model.pressedButtons
                        }
                    }
                    GridLayout {
                        columns: 2
                        columnSpacing: Kirigami.Units.largeSpacing
                        QQC2.Label { text: i18n("Name:"); font.bold: true }
                        QQC2.Label { objectName: "deviceNameLabel"; text: root.model.hasDevice ? root.model.deviceName : i18n("(none)") }
                        QQC2.Label { text: i18n("Model:"); font.bold: true; visible: root.model.modelName !== "" }
                        QQC2.Label { objectName: "deviceModelLabel"; text: root.model.modelName; visible: root.model.modelName !== "" }
                        QQC2.Label { text: i18n("USB id:"); font.bold: true; visible: root.model.usbId !== "" }
                        QQC2.Label { objectName: "deviceUsbIdLabel"; text: root.model.usbId; visible: root.model.usbId !== "" }
                        QQC2.Label { text: i18n("HID version:"); font.bold: true; visible: root.model.hidVersion !== "" }
                        QQC2.Label {
                            objectName: "deviceHidVersionLabel"
                            text: root.model.hidVersion
                            visible: root.model.hidVersion !== ""
                            QQC2.ToolTip.visible: hidHover.hovered
                            QQC2.ToolTip.text: i18n("The version the kernel reports for the device. It is the closest thing to a firmware number, but it is not guaranteed to be one.")
                            HoverHandler { id: hidHover }
                        }
                        QQC2.Label { text: i18n("Path:"); font.bold: true }
                        QQC2.Label { objectName: "devicePathLabel"; text: root.model.devicePath !== "" ? root.model.devicePath : i18n("(unknown)") }
                        QQC2.Label { text: i18n("Axes:"); font.bold: true }
                        QQC2.Label { text: root.model.numAxes }
                        QQC2.Label { text: i18n("Buttons:"); font.bold: true }
                        QQC2.Label { text: root.model.numButtons }
                    }
                }

                Kirigami.Separator { Layout.fillWidth: true }

                Kirigami.FormLayout {
                    Layout.fillWidth: true
                    RowLayout {
                        Kirigami.FormData.label: i18n("LED:")
                        QQC2.ComboBox {
                            objectName: "ledCombo"
                            Layout.preferredWidth: Kirigami.Units.gridUnit * 16
                            model: root.ledNames
                            currentIndex: root.model.led
                            onActivated: root.model.led = currentIndex
                        }
                    }
                    QQC2.CheckBox {
                        objectName: "grabCheck"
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
                    RowLayout {
                        Kirigami.FormData.label: i18n("Key repeat:")
                        QQC2.CheckBox {
                            objectName: "repeatCheck"
                            text: i18n("Repeat held keys every")
                            checked: root.model.repeatMs >= 0
                            onToggled: root.model.repeatMs = checked ? 250 : -1
                        }
                        QQC2.SpinBox {
                            objectName: "repeatSpin"
                            enabled: root.model.repeatMs >= 0
                            from: 10; to: 10000; stepSize: 10; editable: true
                            value: root.model.repeatMs >= 0 ? root.model.repeatMs : 250
                            textFromValue: function (v) { return i18n("%1 ms", v) }
                            valueFromText: function (t) { return parseInt(t) || 250 }
                            onValueModified: root.model.repeatMs = value
                        }
                    }
                }

                Kirigami.Separator { Layout.fillWidth: true }

                QQC2.Label {
                    Layout.fillWidth: true
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                    wrapMode: Text.WordWrap
                    opacity: 0.7
                    text: i18n("Changes take effect immediately when applied, but only last until spacenavd restarts unless you save them to its configuration file.")
                }
                Flow {
                    Layout.fillWidth: true
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                    spacing: Kirigami.Units.smallSpacing
                    QQC2.Button {
                        objectName: "applyLiveButton"
                        icon.name: "media-playback-start"
                        text: i18n("Try Now")
                        enabled: root.model.available && root.model.dirty
                        onClicked: root.model.apply()
                    }
                    QQC2.Button {
                        objectName: "saveButton"
                        icon.name: "document-save"
                        text: i18n("Save to Config File")
                        enabled: root.model.available && root.model.needsSave
                        onClicked: root.model.save()
                    }
                    QQC2.Button {
                        objectName: "restoreButton"
                        icon.name: "document-revert"
                        text: i18n("Restore Saved Config")
                        enabled: root.model.available
                        onClicked: root.model.restoreSaved()
                    }
                    QQC2.Button {
                        objectName: "defaultsButton"
                        icon.name: "edit-reset"
                        text: i18n("Restore Defaults")
                        enabled: root.model.available
                        onClicked: root.model.resetToDefaults()
                    }
                }
            }

            // ---- Bridge page ----------------------------------------------------------
            BridgePage {
                objectName: "bridgePage"
                daemon: kcm.daemon
                buttonCount: root.model.numButtons > 0 ? root.model.numButtons : 2
            }

            // ---- Actions page ---------------------------------------------------------
            ActionsPage {
                objectName: "actionsPage"
                daemon: kcm.daemon
                model: root.model
                buttonCount: root.model.numButtons > 0 ? root.model.numButtons : 2
            }

            // ---- Gamepad page ---------------------------------------------------------
            GamepadPage {
                objectName: "gamepadPage"
                daemon: kcm.daemon
                profiles: kcm.profiles
                settings: root.model
            }
        }
    }
}
