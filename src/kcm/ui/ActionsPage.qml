// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// What each device button does on the desktop: press a key combination or click a mouse button. The daemon keeps
// these, so changes take effect at once; they are not part of Apply.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: page

    required property var daemon // DaemonLink
    required property var model  // SettingsModel: which buttons spacenavd binds itself
    property int buttonCount: 2
    readonly property bool usable: daemon.running && daemon.actionsAvailable
    readonly property var clickIds: ["left", "middle", "right"]
    readonly property var scrollIds: ["up", "down", "left", "right"]

    spacing: Kirigami.Units.largeSpacing

    Kirigami.InlineMessage {
        objectName: "actionsDaemonMissing"
        Layout.fillWidth: true
        visible: !page.daemon.running
        type: Kirigami.MessageType.Warning
        text: i18n("The kspacemouse daemon is not running, so button actions are not available.")
        actions: [
            Kirigami.Action {
                objectName: "actionsStartDaemon"
                icon.name: "media-playback-start-symbolic"
                text: i18n("Start daemon")
                onTriggered: page.daemon.startDaemon()
            }
        ]
    }
    Kirigami.InlineMessage {
        objectName: "actionsUnavailable"
        Layout.fillWidth: true
        visible: page.daemon.running && !page.daemon.actionsAvailable
        type: Kirigami.MessageType.Warning
        text: i18n("This version of the daemon cannot run button actions.")
    }
    Kirigami.InlineMessage {
        objectName: "actionsErrorMessage"
        Layout.fillWidth: true
        visible: page.usable && page.daemon.actionsError !== ""
        type: Kirigami.MessageType.Error
        text: i18n("Input cannot be sent: %1", page.daemon.actionsError)
    }

    QQC2.Label {
        Layout.fillWidth: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
        wrapMode: Text.WordWrap
        text: i18n("Make a button press keys, click, scroll, run a command or play a macro anywhere on the desktop. A tap does it once when you push the button; Hold keeps it going for as long as you hold the button. Changes take effect immediately.")
    }

    Repeater {
        objectName: "actionRows"
        model: Math.min(page.buttonCount, 32)
        delegate: ColumnLayout {
            id: row
            required property int index
            // what the daemon has for this button, and what the user has just picked while it catches up
            readonly property var act: page.daemon.buttonActions[String(index)] || null
            readonly property int daemonMode: act ? ({"keys": 1, "click": 2, "scroll": 3, "run": 4, "macro": 5, "radial": 6}[act.type] || 0) : 0
            property int userMode: -1
            readonly property int mode: userMode >= 0 ? userMode : daemonMode
            readonly property bool boundBySpacenavd: (page.model.buttonAction[index] || 0) !== 0 || (page.model.keyMap[index] || 0) !== 0
            property string problem: ""
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Connections {
                target: page.daemon
                function onBridgeChanged() {
                    // once the daemon reports an action (or confirms "nothing") the daemon is the truth again
                    if (row.daemonMode !== 0 || row.userMode === 0) row.userMode = -1
                }
            }

            function apply() {
                if (row.mode === 1) {
                    if (keysField.text.trim() === "") { row.problem = ""; return }
                    row.problem = page.daemon.setKeysAction(row.index, keysField.text, holdCheck.checked)
                } else if (row.mode === 2) {
                    row.problem = page.daemon.setClickAction(row.index, page.clickIds[clickCombo.currentIndex], holdCheck.checked)
                } else if (row.mode === 3) {
                    row.problem = page.daemon.setScrollAction(row.index, page.scrollIds[scrollDirection.currentIndex], scrollNotches.value, holdCheck.checked)
                } else if (row.mode === 4) {
                    if (runField.text.trim() === "") { row.problem = ""; return }
                    row.problem = page.daemon.setRunAction(row.index, runField.text)
                } else if (row.mode === 5) {
                    if (macroField.text.trim() === "") { row.problem = ""; return }
                    row.problem = page.daemon.setMacroAction(row.index, macroField.text)
                }
            }

            property bool took: false
            RadialEditor {
                id: editor
                onSaveRequested: (slots, count, flick) => {
                    const p = page.daemon.setRadialAction(row.index, slots, count, flick)
                    editor.problem = p
                    if (p === "") { row.took = true; editor.close() }
                }
                onClosed: {
                    if (!row.took && row.daemonMode !== 6) row.userMode = -1 // cancelled: back to what the daemon has
                    row.took = false
                }
            }
            RowLayout {
                spacing: Kirigami.Units.largeSpacing
                QQC2.Label { text: i18n("Button %1", row.index + 1); Layout.preferredWidth: Kirigami.Units.gridUnit * 5 }
                QQC2.ComboBox {
                    objectName: "actionTypeCombo"
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 9
                    enabled: page.usable
                    model: [i18n("Nothing"), i18n("Press keys"), i18n("Click"), i18n("Scroll"), i18n("Run a command"), i18n("Macro"), i18n("Radial menu")]
                    currentIndex: row.mode
                    onActivated: i => {
                        row.userMode = i
                        row.problem = ""
                        if (i === 0) page.daemon.clearButtonAction(row.index)
                        else if (i === 6) editor.edit(row.act && row.act.radial ? row.act.radial : null)
                        else row.apply()
                    }
                }
                QQC2.CheckBox {
                    id: holdCheck
                    objectName: "actionHoldCheck"
                    visible: row.mode >= 1 && row.mode <= 3
                    enabled: page.usable
                    text: row.mode === 3 ? i18n("Keep scrolling") : i18n("Hold")
                    checked: row.act ? !!row.act.hold : false
                    onToggled: row.apply()
                }
            }
            QQC2.TextField {
                id: keysField
                objectName: "actionKeysField"
                visible: row.mode === 1
                enabled: page.usable
                Layout.fillWidth: true
                Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                placeholderText: i18n("Keys joined with +, for example ctrl+shift+z")
                text: row.act && row.act.type === "keys" ? row.act.keys.join("+") : ""
                onEditingFinished: row.apply()
            }
            QQC2.ComboBox {
                id: clickCombo
                objectName: "actionClickCombo"
                visible: row.mode === 2
                enabled: page.usable
                Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                Layout.preferredWidth: Kirigami.Units.gridUnit * 9
                model: [i18n("Left"), i18n("Middle"), i18n("Right")]
                currentIndex: row.act && row.act.type === "click" ? Math.max(0, page.clickIds.indexOf(row.act.button)) : 0
                onActivated: row.apply()
            }
            RowLayout {
                visible: row.mode === 3
                Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                spacing: Kirigami.Units.largeSpacing
                QQC2.ComboBox {
                    id: scrollDirection
                    objectName: "actionScrollDirection"
                    enabled: page.usable
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 7
                    model: [i18n("Up"), i18n("Down"), i18n("Left"), i18n("Right")]
                    currentIndex: row.act && row.act.type === "scroll" ? Math.max(0, page.scrollIds.indexOf(row.act.direction)) : 1
                    onActivated: row.apply()
                }
                QQC2.SpinBox {
                    id: scrollNotches
                    objectName: "actionScrollNotches"
                    enabled: page.usable
                    from: 1
                    to: 20
                    value: row.act && row.act.type === "scroll" ? (row.act.notches || 1) : 1
                    onValueModified: row.apply()
                }
                QQC2.Label { text: i18n("notches"); opacity: 0.7 }
            }
            QQC2.TextField {
                id: runField
                objectName: "actionRunField"
                visible: row.mode === 4
                enabled: page.usable
                Layout.fillWidth: true
                Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                placeholderText: i18n("A command, for example firefox --new-window")
                text: row.act && row.act.type === "run" ? row.act.text : ""
                onEditingFinished: row.apply()
            }
            QQC2.TextField {
                id: macroField
                objectName: "actionMacroField"
                visible: row.mode === 5
                enabled: page.usable
                Layout.fillWidth: true
                Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                placeholderText: i18n("Steps separated by ;, for example ctrl+a; wait 100; ctrl+c")
                text: row.act && row.act.type === "macro" ? row.act.text : ""
                onEditingFinished: row.apply()
            }
            RowLayout {
                visible: row.mode === 6
                Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                spacing: Kirigami.Units.largeSpacing
                QQC2.Label {
                    objectName: "actionRadialSummary"
                    opacity: 0.8
                    text: row.act && row.act.type === "radial" ? row.act.summary : i18n("Not set up yet")
                }
                QQC2.Button {
                    objectName: "actionRadialEdit"
                    enabled: page.usable
                    icon.name: "document-edit"
                    text: i18n("Edit radial menu…")
                    onClicked: editor.edit(row.act && row.act.radial ? row.act.radial : null)
                }
            }
            QQC2.Label {
                objectName: "actionProblem"
                visible: row.problem !== ""
                Layout.fillWidth: true
                Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                wrapMode: Text.WordWrap
                color: Kirigami.Theme.negativeTextColor
                text: row.problem
            }
            QQC2.Label {
                objectName: "actionSpacenavdNote"
                visible: row.boundBySpacenavd
                Layout.fillWidth: true
                Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                wrapMode: Text.WordWrap
                opacity: 0.7
                text: i18n("spacenavd already handles this button (see the Buttons tab), so an action set here will not run until you set it to nothing there.")
            }
        }
    }
}
