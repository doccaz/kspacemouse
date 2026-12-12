// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// A button that puts a shell command on the clipboard, so the user can paste it into a terminal.
import QtQuick
import QtQuick.Controls as QQC2

QQC2.Button {
    id: button

    /// The text copied by a click.
    property string command: ""
    /// True after a click, until the button is left alone for a couple of seconds.
    readonly property bool copied: resetTimer.running

    icon.name: copied ? "emblem-ok-symbolic" : "edit-copy-symbolic"
    text: copied ? i18n("Copied") : i18n("Copy command")

    // Qt Quick has no clipboard API of its own; a hidden TextEdit can copy its selection.
    TextEdit { id: clip; visible: false }
    Timer { id: resetTimer; interval: 2000 }

    onClicked: {
        clip.text = command
        clip.selectAll()
        clip.copy()
        resetTimer.restart()
    }
}
