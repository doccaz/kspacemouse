// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// A short list of strings the user can remove from and add to. It never changes anything itself:
// it announces the new list with listEdited() and shows whatever `model` holds.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: editor

    property var model: []                      // the current list (QStringList)
    property string placeholder: ""
    property var check: function (text) { return "" } // returns a problem description, or "" when fine
    property int maxLength: 253
    readonly property int count: model.length
    readonly property string typed: field.text.trim()
    readonly property string problem: {
        if (typed === "") return ""
        if (editor.model.indexOf(typed) >= 0) return i18n("Already in the list")
        if (typed.length > editor.maxLength) return i18n("Too long")
        return editor.check(typed)
    }
    signal listEdited(var list)

    spacing: Kirigami.Units.smallSpacing

    function add() {
        if (typed === "" || problem !== "") return
        editor.listEdited(editor.model.concat([typed]))
        field.text = ""
    }

    Repeater {
        objectName: editor.objectName + "Rows"
        model: editor.model
        delegate: RowLayout {
            required property int index
            required property string modelData
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            QQC2.Label {
                Layout.fillWidth: true
                Layout.preferredWidth: Kirigami.Units.gridUnit * 8
                elide: Text.ElideMiddle
                text: modelData
            }
            QQC2.ToolButton {
                objectName: "removeButton"
                icon.name: "list-remove"
                display: QQC2.AbstractButton.IconOnly
                text: i18n("Remove %1", modelData)
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: {
                    const l = editor.model.slice()
                    l.splice(index, 1)
                    editor.listEdited(l)
                }
            }
        }
    }
    QQC2.Label {
        visible: editor.count === 0
        opacity: 0.7
        text: i18n("Nothing is allowed")
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Kirigami.Units.smallSpacing
        QQC2.TextField {
            id: field
            objectName: editor.objectName + "Field"
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 8
            placeholderText: editor.placeholder
            onAccepted: editor.add()
        }
        QQC2.Button {
            objectName: editor.objectName + "AddButton"
            text: i18n("Add")
            icon.name: "list-add"
            enabled: editor.typed !== "" && editor.problem === ""
            onClicked: editor.add()
        }
    }
    QQC2.Label {
        objectName: editor.objectName + "Problem"
        Layout.fillWidth: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * 8
        wrapMode: Text.WordWrap
        color: Kirigami.Theme.negativeTextColor
        text: editor.problem
        visible: text !== ""
    }
}
