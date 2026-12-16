// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Per-application profiles: which windows a profile applies to, and which motion settings it changes
// while one of them has focus. Edits are written by the KCM's Apply, together with the other tabs.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: page

    required property var profiles // ProfilesModel
    required property var daemon   // DaemonLink
    property int buttonCount: 2    // how many buttons the device has
    readonly property bool hasCurrent: profiles.current >= 0
    readonly property var axisShort: [i18n("X"), i18n("Y"), i18n("Z"), i18n("Rx"), i18n("Ry"), i18n("Rz")]

    spacing: Kirigami.Units.smallSpacing

    Connections {
        target: page.daemon
        // "Use the Window I'm In": the daemon link reports the next application that gets focus.
        function onWindowPicked(appId, windowClass, title) { page.profiles.useWindow(appId, windowClass) }
    }

    Kirigami.InlineMessage {
        objectName: "daemonMissingMessage"
        Layout.fillWidth: true
        visible: !page.daemon.running
        type: Kirigami.MessageType.Warning
        text: i18n("The kspacemouse daemon is not running. Profiles are saved, but only take effect while it runs.")
        actions: [
            Kirigami.Action {
                objectName: "profilesStartDaemon"
                icon.name: "media-playback-start-symbolic"
                text: i18n("Start daemon")
                onTriggered: page.daemon.startDaemon()
            }
        ]
    }
    Kirigami.InlineMessage {
        objectName: "profilesErrorMessage"
        Layout.fillWidth: true
        visible: page.profiles.lastError !== ""
        type: Kirigami.MessageType.Error
        text: page.profiles.lastError
    }
    QQC2.Label {
        Layout.fillWidth: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
        wrapMode: Text.WordWrap
        text: i18n("A profile changes some motion settings while one of its applications has focus, and puts them back afterwards. The first matching profile in the list wins.")
    }

    // ---- the list ---------------------------------------------------------------------------
    RowLayout {
        Layout.fillWidth: true
        spacing: Kirigami.Units.smallSpacing
        QQC2.ScrollView {
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            Layout.preferredHeight: Kirigami.Units.gridUnit * 11 // four profiles without scrolling
            ListView {
                id: list
                objectName: "profileList"
                clip: true
                model: page.profiles
                currentIndex: page.profiles.current
                delegate: QQC2.ItemDelegate {
                    id: row
                    required property int index
                    required property string id
                    required property string name
                    required property string summary
                    width: ListView.view.width
                    highlighted: index === page.profiles.current
                    onClicked: page.profiles.current = index
                    contentItem: ColumnLayout {
                        spacing: 0
                        RowLayout {
                            QQC2.Label { text: row.name; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }
                            QQC2.Label {
                                visible: page.daemon.activeProfile === row.id
                                text: i18n("● active now")
                                color: row.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.positiveTextColor
                            }
                        }
                        QQC2.Label { text: row.summary; opacity: 0.7; elide: Text.ElideRight; Layout.fillWidth: true }
                    }
                }
                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 2
                    visible: list.count === 0
                    text: i18n("No profiles yet")
                    explanation: i18n("Add one to give an application its own motion settings.")
                }
            }
        }
        ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            QQC2.Button { objectName: "addProfileButton"; icon.name: "list-add"; text: i18n("Add"); Layout.fillWidth: true; onClicked: page.profiles.addProfile() }
            QQC2.Button {
                objectName: "templateProfileButton"
                icon.name: "document-new-from-template"
                text: i18n("From template")
                Layout.fillWidth: true
                onClicked: templateMenu.popup()
                QQC2.Menu {
                    id: templateMenu
                    objectName: "templateMenu"
                    Instantiator {
                        model: page.profiles.templateNames()
                        delegate: QQC2.MenuItem {
                            objectName: "templateItem" + index
                            text: modelData
                            onTriggered: page.profiles.addFromTemplate(index)
                        }
                        onObjectAdded: (index, object) => templateMenu.insertItem(index, object)
                        onObjectRemoved: (index, object) => templateMenu.removeItem(object)
                    }
                }
            }
            QQC2.Button { objectName: "duplicateProfileButton"; icon.name: "edit-copy"; text: i18n("Duplicate"); Layout.fillWidth: true; enabled: page.hasCurrent; onClicked: page.profiles.duplicateCurrent() }
            QQC2.Button { objectName: "removeProfileButton"; icon.name: "list-remove"; text: i18n("Remove"); Layout.fillWidth: true; enabled: page.hasCurrent; onClicked: page.profiles.removeCurrent() }
            QQC2.Button { objectName: "moveUpButton"; icon.name: "go-up"; text: i18n("Move Up"); Layout.fillWidth: true; enabled: page.profiles.current > 0; onClicked: page.profiles.moveCurrent(-1) }
            QQC2.Button { objectName: "moveDownButton"; icon.name: "go-down"; text: i18n("Move Down"); Layout.fillWidth: true; enabled: page.hasCurrent && page.profiles.current < page.profiles.count - 1; onClicked: page.profiles.moveCurrent(1) }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        QQC2.Label { text: i18n("When no profile matches, use:") }
        QQC2.ComboBox {
            id: defaultCombo
            objectName: "defaultCombo"
            Layout.preferredWidth: Kirigami.Units.gridUnit * 12
            readonly property var names: [i18n("No profile")].concat(page.profiles.profileNames)
            readonly property var ids: [""].concat(page.profiles.profileIds)
            model: names
            currentIndex: Math.max(0, ids.indexOf(page.profiles.defaultProfile))
            onActivated: i => page.profiles.defaultProfile = ids[i]
        }
    }

    // ---- the selected profile ---------------------------------------------------------------
    Kirigami.Separator { Layout.fillWidth: true; visible: page.hasCurrent }

    ColumnLayout {
        Layout.fillWidth: true
        visible: page.hasCurrent
        spacing: Kirigami.Units.smallSpacing

        RowLayout {
            QQC2.Label { text: i18n("Name:") }
            QQC2.TextField {
                id: nameField
                objectName: "nameField"
                Layout.fillWidth: true
                text: page.profiles.currentName
                onTextEdited: page.profiles.currentName = text
            }
        }

        Kirigami.Heading { level: 4; text: i18n("Applies to") }
        QQC2.Label {
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            wrapMode: Text.WordWrap
            opacity: 0.7
            text: i18n("A window matches if its application or window class is listed, or its title fits the pattern. Case does not matter.")
        }

        component Chips: Flow {
            id: chips
            property var items: []
            signal removeAt(int i)
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            spacing: Kirigami.Units.smallSpacing
            Repeater {
                model: chips.items
                delegate: QQC2.Button {
                    required property int index
                    required property string modelData
                    text: modelData
                    icon.name: "edit-delete"
                    LayoutMirroring.enabled: true // icon after the text
                    onClicked: chips.removeAt(index)
                }
            }
        }

        RowLayout {
            QQC2.Label { text: i18n("Applications:") }
            QQC2.TextField {
                id: appIdField
                objectName: "appIdField"
                Layout.fillWidth: true
                placeholderText: i18n("e.g. org.blender.Blender")
                onAccepted: addApp.clicked()
            }
            QQC2.Button {
                id: addApp
                objectName: "addAppIdButton"
                icon.name: "list-add"
                text: i18n("Add")
                enabled: appIdField.text.trim() !== ""
                onClicked: { page.profiles.addAppId(appIdField.text); appIdField.clear() }
            }
        }
        Chips { objectName: "appIdChips"; items: page.profiles.currentAppIds; onRemoveAt: i => page.profiles.removeAppIdAt(i) }

        RowLayout {
            QQC2.Label { text: i18n("Window classes:") }
            QQC2.TextField {
                id: classField
                objectName: "classField"
                Layout.fillWidth: true
                placeholderText: i18n("e.g. blender")
                onAccepted: addClass.clicked()
            }
            QQC2.Button {
                id: addClass
                objectName: "addClassButton"
                icon.name: "list-add"
                text: i18n("Add")
                enabled: classField.text.trim() !== ""
                onClicked: { page.profiles.addClass(classField.text); classField.clear() }
            }
        }
        Chips { objectName: "classChips"; items: page.profiles.currentClasses; onRemoveAt: i => page.profiles.removeClassAt(i) }

        RowLayout {
            QQC2.Label { text: i18n("Title pattern:") }
            QQC2.TextField {
                objectName: "titlePatternField"
                Layout.fillWidth: true
                placeholderText: i18n("optional regular expression")
                text: page.profiles.currentTitleRegex
                onTextEdited: page.profiles.currentTitleRegex = text
            }
        }
        QQC2.Label {
            objectName: "titlePatternError"
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            wrapMode: Text.WordWrap
            visible: page.profiles.titleRegexError !== ""
            color: Kirigami.Theme.negativeTextColor
            text: i18n("This pattern is not valid: %1", page.profiles.titleRegexError)
        }

        RowLayout {
            QQC2.Button {
                objectName: "pickWindowButton"
                icon.name: "window"
                text: page.daemon.picking ? i18n("Cancel — waiting for another window…") : i18n("Use the Window I'm In…")
                enabled: page.daemon.running
                onClicked: page.daemon.picking ? page.daemon.cancelPicking() : page.daemon.startPicking()
            }
            QQC2.Label {
                Layout.fillWidth: true
                Layout.preferredWidth: Kirigami.Units.gridUnit * 4
                wrapMode: Text.WordWrap
                opacity: 0.7
                text: page.daemon.picking ? i18n("Switch to the application you want; it is added when it gets focus.")
                    : (page.daemon.running ? i18n("Then switch to the application.") : i18n("Needs the daemon."))
            }
        }

        // ---- what the profile changes -------------------------------------------------------
        Kirigami.Heading { level: 4; text: i18n("Changes while it applies") }
        QQC2.Label {
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            wrapMode: Text.WordWrap
            opacity: 0.7
            text: i18n("Only ticked settings are changed; everything else stays as set on the other tabs.")
        }

        RowLayout {
            QQC2.CheckBox {
                objectName: "overrideSensitivityCheck"
                text: i18n("Overall sensitivity")
                checked: page.profiles.overrideSensitivity
                onToggled: page.profiles.overrideSensitivity = checked
            }
            QQC2.Slider {
                Layout.fillWidth: true
                Layout.minimumWidth: Kirigami.Units.gridUnit * 4
                enabled: page.profiles.overrideSensitivity
                from: 0.1; to: 4.0; stepSize: 0.05
                value: page.profiles.sensitivity
                onMoved: page.profiles.sensitivity = value
            }
            QQC2.SpinBox {
                objectName: "sensitivitySpin"
                enabled: page.profiles.overrideSensitivity
                from: 10; to: 400; stepSize: 5; editable: true
                value: Math.round(page.profiles.sensitivity * 100)
                textFromValue: function (v) { return (v / 100).toFixed(2) }
                valueFromText: function (t) { return Math.round(parseFloat(t.replace(",", ".")) * 100) || 100 }
                onValueModified: page.profiles.sensitivity = value / 100
            }
        }

        QQC2.CheckBox {
            objectName: "overrideAxisCheck"
            text: i18n("Sensitivity of each axis")
            checked: page.profiles.overrideAxisSensitivity
            onToggled: page.profiles.overrideAxisSensitivity = checked
        }
        Flow {
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            Layout.leftMargin: Kirigami.Units.gridUnit
            spacing: Kirigami.Units.largeSpacing
            enabled: page.profiles.overrideAxisSensitivity
            Repeater {
                model: 6
                delegate: RowLayout {
                    required property int index
                    spacing: Kirigami.Units.smallSpacing
                    QQC2.Label { text: page.axisShort[index] }
                    QQC2.SpinBox {
                        objectName: "axisSensitivitySpin" + index
                        from: 10; to: 400; stepSize: 5; editable: true
                        value: Math.round(page.profiles.axisSensitivity[index] * 100)
                        textFromValue: function (v) { return (v / 100).toFixed(2) }
                        valueFromText: function (t) { return Math.round(parseFloat(t.replace(",", ".")) * 100) || 100 }
                        onValueModified: page.profiles.setAxisSensitivityAt(index, value / 100)
                    }
                }
            }
        }

        QQC2.CheckBox {
            objectName: "overrideInvertCheck"
            text: i18n("Which axes are inverted")
            checked: page.profiles.overrideInvert
            onToggled: page.profiles.overrideInvert = checked
        }
        Flow {
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            Layout.leftMargin: Kirigami.Units.gridUnit
            spacing: Kirigami.Units.largeSpacing
            enabled: page.profiles.overrideInvert
            Repeater {
                objectName: "invertChecks"
                model: 6
                delegate: QQC2.CheckBox {
                    required property int index
                    objectName: "invertCheck" + index
                    text: i18n("Invert %1", page.axisShort[index])
                    checked: page.profiles.inverted[index]
                    onToggled: page.profiles.setInvertedAt(index, checked)
                }
            }
        }

        RowLayout {
            QQC2.CheckBox {
                objectName: "overrideSwapCheck"
                text: i18n("Swap Y and Z")
                checked: page.profiles.overrideSwapYZ
                onToggled: page.profiles.overrideSwapYZ = checked
            }
            QQC2.CheckBox {
                objectName: "swapCheck"
                enabled: page.profiles.overrideSwapYZ
                text: i18n("on")
                checked: page.profiles.swapYZ
                onToggled: page.profiles.swapYZ = checked
            }
        }

        // ---- how browser CAD responds while it applies ----------------------------------------
        Kirigami.Heading { level: 4; text: i18n("In browser CAD (the web bridge)") }
        QQC2.Label {
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            wrapMode: Text.WordWrap
            opacity: 0.7
            text: i18n("Only for web CAD such as Onshape, so set it on the profile of your browser (or the default one). Anything left off uses the Bridge tab's setting.")
        }
        RowLayout {
            Layout.fillWidth: true
            QQC2.CheckBox {
                objectName: "overrideBridgeDeadZoneCheck"
                text: i18n("Dead zone")
                checked: page.profiles.overrideBridgeDeadZone
                onToggled: page.profiles.overrideBridgeDeadZone = checked
            }
            QQC2.Slider {
                objectName: "profileDeadZoneSlider"
                Layout.fillWidth: true
                Layout.preferredWidth: Kirigami.Units.gridUnit * 6
                enabled: page.profiles.overrideBridgeDeadZone
                from: 0; to: 100; stepSize: 1
                value: page.profiles.bridgeDeadZone
                onMoved: page.profiles.bridgeDeadZone = value
            }
            QQC2.Label { text: page.profiles.bridgeDeadZone.toFixed(0); Layout.preferredWidth: Kirigami.Units.gridUnit * 2 }
        }
        RowLayout {
            Layout.fillWidth: true
            QQC2.CheckBox {
                objectName: "overrideBridgeCurveCheck"
                text: i18n("Curve")
                checked: page.profiles.overrideBridgeCurve
                onToggled: page.profiles.overrideBridgeCurve = checked
            }
            QQC2.Slider {
                objectName: "profileCurveSlider"
                Layout.fillWidth: true
                Layout.preferredWidth: Kirigami.Units.gridUnit * 6
                enabled: page.profiles.overrideBridgeCurve
                from: 0.5; to: 3; stepSize: 0.05
                value: page.profiles.bridgeCurve
                onMoved: page.profiles.bridgeCurve = value
            }
            QQC2.Label { text: page.profiles.bridgeCurve.toFixed(2); Layout.preferredWidth: Kirigami.Units.gridUnit * 2 }
        }

        // ---- the virtual joystick for games ---------------------------------------------------
        Kirigami.Heading { level: 4; text: i18n("In games (the virtual joystick)") }
        QQC2.Label {
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            wrapMode: Text.WordWrap
            opacity: 0.7
            text: i18n("Turn this on for the profile of a game, and the puck becomes a joystick while that game is in front (see the Gamepad tab). Saved with Apply, like the rest of the profile.")
        }
        QQC2.CheckBox {
            objectName: "joystickEnabledCheck"
            text: i18n("Use the puck as a joystick")
            checked: page.profiles.joystickEnabled
            onToggled: page.profiles.joystickEnabled = checked
        }
        QQC2.Label {
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            wrapMode: Text.WordWrap
            visible: page.profiles.joystickEnabled
            opacity: 0.7
            text: i18n("Buttons that become joystick buttons (leave one off to keep its action, for example the radial menu):")
        }
        Flow {
            Layout.fillWidth: true
            visible: page.profiles.joystickEnabled
            spacing: Kirigami.Units.largeSpacing
            Repeater {
                objectName: "joystickButtonChecks"
                model: Math.min(page.buttonCount, 32)
                delegate: QQC2.CheckBox {
                    id: jbox
                    required property int index
                    text: i18n("Button %1", index)
                    checked: page.profiles.joystickButtonOwned(index)
                    // the model answers by button number, not through a property, so re-read it when the profile changes
                    Connections {
                        target: page.profiles
                        function onProfileChanged() { jbox.checked = page.profiles.joystickButtonOwned(jbox.index) }
                        function onCurrentChanged() { jbox.checked = page.profiles.joystickButtonOwned(jbox.index) }
                    }
                    onToggled: page.profiles.setJoystickButtonOwned(index, checked)
                }
            }
        }

        // ---- what the buttons do while it applies --------------------------------------------
        Kirigami.Heading { level: 4; text: i18n("Buttons while it applies") }
        QQC2.Label {
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            wrapMode: Text.WordWrap
            opacity: 0.7
            text: i18n("A button can do something else here than it does everywhere (see the Actions tab), or nothing at all. Saved with Apply, like the rest of the profile.")
        }
        Repeater {
            objectName: "profileButtonRows"
            model: Math.min(page.buttonCount, 32)
            delegate: ColumnLayout {
                id: brow
                required property int index
                readonly property var say: page.profiles.buttons[String(index)] || null
                // 0 same as everywhere, 1 nothing, 2 press keys, 3 click, 4 scroll, 5 run a command, 6 macro, 7 radial menu
                readonly property int modelMode: say ? ({"nothing": 1, "keys": 2, "click": 3, "scroll": 4, "run": 5, "macro": 6, "radial": 7}[say.mode] || 0) : 0
                property int userMode: -1
                readonly property int mode: userMode >= 0 ? userMode : modelMode
                property string problem: ""
                readonly property var clickIds: ["left", "middle", "right"]
                readonly property var scrollIds: ["up", "down", "left", "right"]
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                Connections {
                    target: page.profiles
                    function onProfileChanged() { if (brow.modelMode !== 0 || brow.userMode === 0 || brow.userMode === 1) brow.userMode = -1 }
                    function onCurrentChanged() { brow.userMode = -1; brow.problem = "" }
                }

                function apply() {
                    if (brow.mode === 2) {
                        if (keysField.text.trim() === "") { brow.problem = ""; return }
                        brow.problem = page.profiles.setButtonKeys(brow.index, keysField.text, holdCheck.checked)
                    } else if (brow.mode === 3) {
                        brow.problem = page.profiles.setButtonClick(brow.index, brow.clickIds[clickCombo.currentIndex], holdCheck.checked)
                    } else if (brow.mode === 4) {
                        brow.problem = page.profiles.setButtonScroll(brow.index, brow.scrollIds[scrollDirection.currentIndex], scrollNotches.value, holdCheck.checked)
                    } else if (brow.mode === 5) {
                        if (runField.text.trim() === "") { brow.problem = ""; return }
                        brow.problem = page.profiles.setButtonRun(brow.index, runField.text)
                    } else if (brow.mode === 6) {
                        if (macroField.text.trim() === "") { brow.problem = ""; return }
                        brow.problem = page.profiles.setButtonMacro(brow.index, macroField.text)
                    }
                }

                property bool took: false
                RadialEditor {
                    id: editor
                    onSaveRequested: (slots, count, flick) => {
                        const p = page.profiles.setButtonRadial(brow.index, slots, count, flick)
                        editor.problem = p
                        if (p === "") { brow.took = true; editor.close() }
                    }
                    onClosed: {
                        if (!brow.took && brow.modelMode !== 7) brow.userMode = -1
                        brow.took = false
                    }
                }
                RowLayout {
                    spacing: Kirigami.Units.largeSpacing
                    QQC2.Label { text: i18n("Button %1", brow.index + 1); Layout.preferredWidth: Kirigami.Units.gridUnit * 5 }
                    QQC2.ComboBox {
                        objectName: "profileButtonMode"
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                        model: [i18n("Same as everywhere"), i18n("Nothing"), i18n("Press keys"), i18n("Click"), i18n("Scroll"), i18n("Run a command"), i18n("Macro"), i18n("Radial menu")]
                        currentIndex: brow.mode
                        onActivated: i => {
                            brow.userMode = i
                            brow.problem = ""
                            if (i === 0) page.profiles.clearButton(brow.index)
                            else if (i === 1) page.profiles.setButtonNothing(brow.index)
                            else if (i === 7) editor.edit(brow.say && brow.say.radial ? brow.say.radial : null)
                            else brow.apply()
                        }
                    }
                    QQC2.CheckBox {
                        id: holdCheck
                        objectName: "profileButtonHold"
                        visible: brow.mode >= 2 && brow.mode <= 4
                        text: brow.mode === 4 ? i18n("Keep scrolling") : i18n("Hold")
                        checked: brow.say ? !!brow.say.hold : false
                        onToggled: brow.apply()
                    }
                }
                QQC2.TextField {
                    id: keysField
                    objectName: "profileButtonKeys"
                    visible: brow.mode === 2
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                    placeholderText: i18n("Keys joined with +, for example ctrl+shift+z")
                    text: brow.say && brow.say.mode === "keys" ? brow.say.keys : ""
                    onEditingFinished: brow.apply()
                }
                QQC2.ComboBox {
                    id: clickCombo
                    objectName: "profileButtonClick"
                    visible: brow.mode === 3
                    Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 9
                    model: [i18n("Left"), i18n("Middle"), i18n("Right")]
                    currentIndex: brow.say && brow.say.mode === "click" ? Math.max(0, brow.clickIds.indexOf(brow.say.mouse)) : 0
                    onActivated: brow.apply()
                }
                RowLayout {
                    visible: brow.mode === 4
                    Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                    spacing: Kirigami.Units.largeSpacing
                    QQC2.ComboBox {
                        id: scrollDirection
                        objectName: "profileButtonScrollDirection"
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 7
                        model: [i18n("Up"), i18n("Down"), i18n("Left"), i18n("Right")]
                        currentIndex: brow.say && brow.say.mode === "scroll" ? Math.max(0, brow.scrollIds.indexOf(brow.say.direction)) : 1
                        onActivated: brow.apply()
                    }
                    QQC2.SpinBox {
                        id: scrollNotches
                        objectName: "profileButtonScrollNotches"
                        from: 1
                        to: 20
                        value: brow.say && brow.say.mode === "scroll" ? (brow.say.notches || 1) : 1
                        onValueModified: brow.apply()
                    }
                    QQC2.Label { text: i18n("notches"); opacity: 0.7 }
                }
                QQC2.TextField {
                    id: runField
                    objectName: "profileButtonRun"
                    visible: brow.mode === 5
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                    placeholderText: i18n("A command, for example firefox --new-window")
                    text: brow.say && brow.say.mode === "run" ? brow.say.command : ""
                    onEditingFinished: brow.apply()
                }
                QQC2.TextField {
                    id: macroField
                    objectName: "profileButtonMacro"
                    visible: brow.mode === 6
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                    placeholderText: i18n("Steps separated by ;, for example ctrl+a; wait 100; ctrl+c")
                    text: brow.say && brow.say.mode === "macro" ? brow.say.macro : ""
                    onEditingFinished: brow.apply()
                }
                RowLayout {
                    visible: brow.mode === 7
                    Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                    spacing: Kirigami.Units.largeSpacing
                    QQC2.Label {
                        objectName: "profileButtonRadialSummary"
                        opacity: 0.8
                        text: brow.say && brow.say.mode === "radial" ? brow.say.summary : i18n("Not set up yet")
                    }
                    QQC2.Button {
                        objectName: "profileButtonRadialEdit"
                        icon.name: "document-edit"
                        text: i18n("Edit radial menu…")
                        onClicked: editor.edit(brow.say && brow.say.radial ? brow.say.radial : null)
                    }
                }
                QQC2.Label {
                    objectName: "profileButtonProblem"
                    visible: brow.problem !== ""
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                    wrapMode: Text.WordWrap
                    color: Kirigami.Theme.negativeTextColor
                    text: brow.problem
                }
            }
        }
    }
}
