// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// The puck as a virtual joystick for games: the master switch and how the device introduces itself. It lives in the
// daemon, so changes here take effect at once; they are not part of Apply. Which profiles use it (and which buttons
// become joystick buttons) is set on the Profiles tab.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: page

    required property var daemon   // DaemonLink
    required property var profiles // ProfilesModel
    required property var settings // SettingsModel
    readonly property bool usable: daemon.running && daemon.joystickAvailable
    readonly property var presets: daemon.joystickPresets

    // What the fields say, and whether they differ from what the daemon has.
    property bool userEdited: false
    readonly property int vendorValue: /^[0-9a-fA-F]{1,4}$/.test(vendorField.text.trim()) ? parseInt(vendorField.text.trim(), 16) : -1
    readonly property int productValue: /^[0-9a-fA-F]{1,4}$/.test(productField.text.trim()) ? parseInt(productField.text.trim(), 16) : -1
    readonly property bool identityValid: nameField.text.trim() !== "" && vendorValue >= 0 && productValue >= 0
    readonly property bool identityChanged: nameField.text.trim() !== daemon.joystickName || vendorValue !== daemon.joystickVendor
        || productValue !== daemon.joystickProduct || buttonsSpin.value !== daemon.joystickButtons

    spacing: Kirigami.Units.largeSpacing

    function hex4(v) {
        let s = Number(v).toString(16)
        while (s.length < 4) s = "0" + s
        return s
    }
    function load() {
        nameField.text = daemon.joystickName
        vendorField.text = daemon.joystickAvailable ? hex4(daemon.joystickVendor) : ""
        productField.text = daemon.joystickAvailable ? hex4(daemon.joystickProduct) : ""
        buttonsSpin.value = daemon.joystickButtons > 0 ? daemon.joystickButtons : 12
        userEdited = false
    }
    function presetIndexFor(vendor, product) {
        for (let i = 0; i < presets.length; ++i)
            if (presets[i].vendor === vendor && presets[i].product === product) return i
        return presets.length // Custom
    }

    Component.onCompleted: load()
    Connections {
        target: page.daemon
        // Follow the daemon, unless the person is in the middle of editing the identity.
        function onJoystickChanged() { if (!page.userEdited) page.load() }
        function onRunningChanged() { if (!page.userEdited) page.load() }
    }

    Kirigami.InlineMessage {
        objectName: "gamepadDaemonMissing"
        Layout.fillWidth: true
        visible: !page.daemon.running
        type: Kirigami.MessageType.Warning
        text: i18n("The kspacemouse daemon is not running, so the gamepad mode is not available.")
        actions: [
            Kirigami.Action {
                objectName: "gamepadStartDaemon"
                icon.name: "media-playback-start-symbolic"
                text: i18n("Start daemon")
                onTriggered: page.daemon.startDaemon()
            }
        ]
    }
    Kirigami.InlineMessage {
        objectName: "gamepadUnavailable"
        Layout.fillWidth: true
        visible: page.daemon.running && !page.daemon.joystickAvailable
        type: Kirigami.MessageType.Warning
        text: i18n("This version of the daemon has no gamepad mode.")
    }

    QQC2.Label {
        Layout.fillWidth: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
        wrapMode: Text.WordWrap
        text: i18n("Games read joysticks, not 3D mice. In gamepad mode the daemon creates a virtual joystick that follows the puck (six axes and the buttons), so a game can use it. It only exists while a profile that turns it on applies, for example the one for your game.")
    }
    Kirigami.InlineMessage {
        objectName: "gamepadLiveNote"
        Layout.fillWidth: true
        visible: page.usable
        type: Kirigami.MessageType.Information
        text: i18n("The settings on this page take effect immediately; they do not wait for Apply (Apply is for the other tabs).")
    }

    QQC2.Switch {
        objectName: "gamepadSwitch"
        text: i18n("Allow gamepad mode")
        enabled: page.usable
        checked: page.daemon.joystickAllowed
        onToggled: page.daemon.setJoystickAllowed(checked)
    }
    QQC2.Label {
        objectName: "gamepadStatus"
        Layout.fillWidth: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
        wrapMode: Text.WordWrap
        visible: page.usable
        opacity: 0.7
        text: !page.daemon.joystickAllowed ? i18n("Off: no profile can use the joystick.")
            : page.daemon.joystickActive ? i18n("On now: the virtual joystick \"%1\" follows the puck.", page.daemon.joystickName)
            : i18n("Ready: the virtual joystick appears when a profile that uses it applies.")
    }
    Kirigami.InlineMessage {
        objectName: "gamepadError"
        Layout.fillWidth: true
        visible: page.usable && page.daemon.joystickError !== ""
        type: Kirigami.MessageType.Error
        text: page.daemon.joystickError
    }
    Kirigami.InlineMessage {
        objectName: "gamepadNoProfile"
        Layout.fillWidth: true
        visible: page.usable && page.daemon.joystickAllowed && page.profiles.joystickProfileCount === 0
        type: Kirigami.MessageType.Information
        text: i18n("No profile uses the joystick yet. On the Profiles tab, pick the profile of your game and turn on \"Use the puck as a joystick\".")
    }
    Kirigami.InlineMessage {
        objectName: "gamepadGrabWarning"
        Layout.fillWidth: true
        visible: page.usable && !page.settings.grab && page.profiles.joystickProfileCount > 0
        type: Kirigami.MessageType.Warning
        text: i18n("\"Grab the device\" is off (Device tab), so games can also see the real 3D mouse next to the virtual joystick, and may react twice. Turn it on to give the puck to this daemon only.")
    }

    Kirigami.Separator { Layout.fillWidth: true }
    Kirigami.Heading { level: 4; text: i18n("How the joystick introduces itself") }
    QQC2.Label {
        Layout.fillWidth: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
        wrapMode: Text.WordWrap
        opacity: 0.7
        text: i18n("Games (through SDL) look a device up by its vendor and product number. An unknown one is taken for a gamepad whose triggers only go one way, so the default is a real joystick's number.")
    }

    RowLayout {
        Layout.fillWidth: true
        QQC2.Label { text: i18n("Preset") }
        QQC2.ComboBox {
            objectName: "gamepadPresetCombo"
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 8
            enabled: page.usable
            model: {
                const l = []
                for (let i = 0; i < page.presets.length; ++i) l.push(page.presets[i].label)
                l.push(i18n("Custom"))
                return l
            }
            currentIndex: page.presetIndexFor(page.vendorValue, page.productValue)
            onActivated: index => {
                if (index >= page.presets.length) return
                const p = page.presets[index]
                nameField.text = p.name
                vendorField.text = page.hex4(p.vendor)
                productField.text = page.hex4(p.product)
                page.userEdited = true
            }
        }
    }
    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: Kirigami.Units.largeSpacing
        QQC2.Label { text: i18n("Name") }
        QQC2.TextField {
            id: nameField
            objectName: "gamepadNameField"
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 8
            enabled: page.usable
            maximumLength: 79
            onTextEdited: page.userEdited = true
        }
        QQC2.Label { text: i18n("Vendor (hex)") }
        QQC2.TextField {
            id: vendorField
            objectName: "gamepadVendorField"
            Layout.preferredWidth: Kirigami.Units.gridUnit * 5
            enabled: page.usable
            maximumLength: 4
            inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhPreferLowercase
            color: page.vendorValue < 0 ? Kirigami.Theme.negativeTextColor : Kirigami.Theme.textColor
            onTextEdited: page.userEdited = true
        }
        QQC2.Label { text: i18n("Product (hex)") }
        QQC2.TextField {
            id: productField
            objectName: "gamepadProductField"
            Layout.preferredWidth: Kirigami.Units.gridUnit * 5
            enabled: page.usable
            maximumLength: 4
            inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhPreferLowercase
            color: page.productValue < 0 ? Kirigami.Theme.negativeTextColor : Kirigami.Theme.textColor
            onTextEdited: page.userEdited = true
        }
        QQC2.Label { text: i18n("Buttons") }
        QQC2.SpinBox {
            id: buttonsSpin
            objectName: "gamepadButtonsSpin"
            enabled: page.usable
            from: 1; to: 32
            onValueModified: page.userEdited = true
        }
    }
    RowLayout {
        Layout.fillWidth: true
        QQC2.Button {
            objectName: "gamepadApplyIdentity"
            text: i18n("Use this identity")
            icon.name: "dialog-ok-apply"
            enabled: page.usable && page.identityValid && page.identityChanged
            onClicked: {
                page.daemon.setJoystickIdentity(nameField.text.trim(), page.vendorValue, page.productValue, buttonsSpin.value)
                page.userEdited = false
            }
        }
        QQC2.Button {
            objectName: "gamepadRevertIdentity"
            text: i18n("Undo edits")
            enabled: page.userEdited
            onClicked: page.load()
        }
    }
    Item { Layout.fillHeight: true }
}
