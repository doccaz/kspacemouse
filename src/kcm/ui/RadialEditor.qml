// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Edits a radial menu: how many slices it has (4 or 8), what each is called and what it does. The page that opens it
// decides where the result goes (the daemon's global button action, or a profile's) by answering saveRequested.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.Dialog {
    id: dlg
    objectName: "radialEditor"
    // Not the row it is declared in: the dialog sizes itself from its parent, and a button row is a few pixels tall
    parent: QQC2.Overlay.overlay

    /// A problem to show (what the page's save said was wrong); cleared when the user edits.
    property string problem: ""
    property int slotCount: 4
    property bool flick: false
    property var initial: []
    readonly property var names4: [i18n("Up"), i18n("Right"), i18n("Down"), i18n("Left")]
    readonly property var names8: [i18n("Up"), i18n("Up right"), i18n("Right"), i18n("Down right"), i18n("Down"), i18n("Down left"), i18n("Left"), i18n("Up left")]
    readonly property var modes: ["nothing", "keys", "click", "scroll", "run", "macro"]
    readonly property var clickIds: ["left", "middle", "right"]
    readonly property var scrollIds: ["up", "down", "left", "right"]

    /// The page answers with the problem text (empty: it took the menu and the dialog closes).
    signal saveRequested(var slots, int slotCount, bool flick)

    title: i18n("Radial menu")
    preferredWidth: Kirigami.Units.gridUnit * 34
    padding: Kirigami.Units.largeSpacing
    standardButtons: Kirigami.Dialog.NoButton
    customFooterActions: [
        Kirigami.Action {
            objectName: "radialSave"
            text: i18n("Save")
            icon.name: "dialog-ok"
            onTriggered: dlg.trySave()
        },
        Kirigami.Action {
            objectName: "radialCancel"
            text: i18n("Cancel")
            icon.name: "dialog-cancel"
            onTriggered: dlg.close()
        }
    ]

    /// Open the editor on \a radial ({slotCount, flick, slots}, as the model describes it) or on a fresh menu.
    function edit(radial) {
        dlg.problem = ""
        dlg.initial = radial && radial.slots ? radial.slots : []
        dlg.slotCount = radial && radial.slotCount ? radial.slotCount : 4
        dlg.flick = radial ? !!radial.flick : false
        for (let i = 0; i < rows.count; ++i) {
            const it = rows.itemAt(i)
            if (it) it.load(dlg.initial[i])
        }
        dlg.open()
    }

    function slots() {
        const out = []
        for (let i = 0; i < dlg.slotCount; ++i) {
            const it = rows.itemAt(i)
            out.push(it ? it.spec() : {"mode": "nothing", "label": ""})
        }
        return out
    }

    function trySave() {
        dlg.problem = ""
        dlg.saveRequested(dlg.slots(), dlg.slotCount, dlg.flick)
    }

    ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        QQC2.Label {
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 20
            wrapMode: Text.WordWrap
            text: i18n("Tap the button to open the menu, push the puck toward a slice and tap again to pick it. Each slice does what an ordinary action does once. Slices count clockwise from the top.")
        }
        RowLayout {
            spacing: Kirigami.Units.largeSpacing
            QQC2.Label { text: i18n("Slices") }
            QQC2.ComboBox {
                objectName: "radialSliceCount"
                model: ["4", "8"]
                currentIndex: dlg.slotCount === 8 ? 1 : 0
                onActivated: i => { dlg.slotCount = i === 1 ? 8 : 4; dlg.problem = "" }
            }
            QQC2.CheckBox {
                objectName: "radialFlick"
                text: i18n("Also pick by pushing the puck all the way out")
                checked: dlg.flick
                onToggled: dlg.flick = checked
            }
        }

        Repeater {
            id: rows
            objectName: "radialRows"
            model: dlg.slotCount
            delegate: ColumnLayout {
                id: row
                required property int index
                property int mode: 0
                spacing: Kirigami.Units.smallSpacing
                Layout.fillWidth: true

                function load(s) {
                    const v = s || {}
                    row.mode = Math.max(0, dlg.modes.indexOf(v.mode || "nothing"))
                    labelField.text = v.label || ""
                    keysField.text = v.mode === "keys" ? (v.text || "") : ""
                    runField.text = v.mode === "run" ? (v.text || "") : ""
                    macroField.text = v.mode === "macro" ? (v.text || "") : ""
                    clickCombo.currentIndex = Math.max(0, dlg.clickIds.indexOf(v.mouse || "left"))
                    scrollDirection.currentIndex = Math.max(0, dlg.scrollIds.indexOf(v.direction || "down"))
                    scrollNotches.value = v.notches || 1
                }
                function spec() {
                    const m = dlg.modes[row.mode]
                    return {
                        "label": labelField.text,
                        "mode": m,
                        "text": m === "keys" ? keysField.text : (m === "run" ? runField.text : (m === "macro" ? macroField.text : "")),
                        "mouse": dlg.clickIds[clickCombo.currentIndex],
                        "direction": dlg.scrollIds[scrollDirection.currentIndex],
                        "notches": scrollNotches.value
                    }
                }
                Component.onCompleted: load(dlg.initial[index])

                RowLayout {
                    spacing: Kirigami.Units.largeSpacing
                    QQC2.Label {
                        text: (dlg.slotCount === 8 ? dlg.names8 : dlg.names4)[row.index]
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 5
                    }
                    QQC2.TextField {
                        id: labelField
                        objectName: "radialLabel"
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 8
                        maximumLength: 24
                        placeholderText: i18n("Name (optional)")
                        onTextEdited: dlg.problem = ""
                    }
                    QQC2.ComboBox {
                        objectName: "radialMode"
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 9
                        model: [i18n("Nothing"), i18n("Press keys"), i18n("Click"), i18n("Scroll"), i18n("Run a command"), i18n("Macro")]
                        currentIndex: row.mode
                        onActivated: i => { row.mode = i; dlg.problem = "" }
                    }
                }
                QQC2.TextField {
                    id: keysField
                    objectName: "radialKeys"
                    visible: row.mode === 1
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                    placeholderText: i18n("Keys joined with +, for example ctrl+insert")
                    onTextEdited: dlg.problem = ""
                }
                QQC2.ComboBox {
                    id: clickCombo
                    objectName: "radialClick"
                    visible: row.mode === 2
                    Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 9
                    model: [i18n("Left"), i18n("Middle"), i18n("Right")]
                }
                RowLayout {
                    visible: row.mode === 3
                    Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                    spacing: Kirigami.Units.largeSpacing
                    QQC2.ComboBox {
                        id: scrollDirection
                        objectName: "radialScrollDirection"
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 7
                        model: [i18n("Up"), i18n("Down"), i18n("Left"), i18n("Right")]
                    }
                    QQC2.SpinBox {
                        id: scrollNotches
                        objectName: "radialScrollNotches"
                        from: 1
                        to: 20
                    }
                    QQC2.Label { text: i18n("notches"); opacity: 0.7 }
                }
                QQC2.TextField {
                    id: runField
                    objectName: "radialRun"
                    visible: row.mode === 4
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                    placeholderText: i18n("A command, for example firefox --new-window")
                    onTextEdited: dlg.problem = ""
                }
                QQC2.TextField {
                    id: macroField
                    objectName: "radialMacro"
                    visible: row.mode === 5
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.gridUnit * 5 + Kirigami.Units.largeSpacing
                    placeholderText: i18n("Steps separated by ;, for example ctrl+a; wait 100; ctrl+c")
                    onTextEdited: dlg.problem = ""
                }
            }
        }

        QQC2.Label {
            objectName: "radialProblem"
            visible: dlg.problem !== ""
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 20
            wrapMode: Text.WordWrap
            color: Kirigami.Theme.negativeTextColor
            text: dlg.problem
        }
    }
}
