// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// The web bridge: lets browser-based CAD (Onshape) and web apps that speak 3Dconnexion's web protocol use the
// 3D mouse. It lives in the daemon, so changes here take effect at once; they are not part of Apply.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: page

    required property var daemon // DaemonLink
    property int buttonCount: 2   // how many buttons the device has
    readonly property string state: daemon.bridgeState
    readonly property bool usable: daemon.running && daemon.bridgeAvailable

    spacing: Kirigami.Units.largeSpacing

    function validOrigin(text) {
        const t = text.trim().toLowerCase()
        if (t.indexOf("*") >= 0) return i18n("Wildcards are not allowed")
        if (t.indexOf("https://") !== 0) return i18n("Must start with https://")
        const m = /^https:\/\/([a-z0-9]([a-z0-9.-]*[a-z0-9])?)(:([0-9]{1,5}))?$/.exec(t)
        if (!m) return i18n("Use only the site, for example https://cad.example.com")
        if (m[4] !== undefined && (Number(m[4]) < 1 || Number(m[4]) > 65535)) return i18n("Not a valid port")
        return ""
    }

    Kirigami.InlineMessage {
        objectName: "bridgeDaemonMissing"
        Layout.fillWidth: true
        visible: !page.daemon.running
        type: Kirigami.MessageType.Warning
        text: i18n("The kspacemouse daemon is not running, so the web bridge is not available.")
        actions: [
            Kirigami.Action {
                objectName: "bridgeStartDaemon"
                icon.name: "media-playback-start-symbolic"
                text: i18n("Start daemon")
                onTriggered: page.daemon.startDaemon()
            }
        ]
    }
    Kirigami.InlineMessage {
        objectName: "bridgeUnavailable"
        Layout.fillWidth: true
        visible: page.daemon.running && !page.daemon.bridgeAvailable
        type: Kirigami.MessageType.Warning
        text: i18n("This version of the daemon has no web bridge.")
    }

    QQC2.Label {
        Layout.fillWidth: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
        wrapMode: Text.WordWrap
        text: i18n("The web bridge lets CAD programs that run in your browser, such as Onshape, move their view with your 3D mouse. It is off until you turn it on, and it only talks to this computer.")
    }
    Kirigami.InlineMessage {
        objectName: "bridgeLiveNote"
        Layout.fillWidth: true
        visible: page.usable
        type: Kirigami.MessageType.Information
        text: i18n("Everything on this page takes effect immediately; it does not wait for Apply (Apply is for the other tabs).")
    }

    RowLayout {
        spacing: Kirigami.Units.largeSpacing
        QQC2.Switch {
            objectName: "bridgeSwitch"
            text: i18n("Enable the web bridge")
            enabled: page.usable
            checked: page.daemon.bridgeEnabled
            onToggled: page.daemon.setBridgeEnabled(checked)
        }
    }

    QQC2.Label {
        objectName: "bridgeStatus"
        Layout.fillWidth: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
        wrapMode: Text.WordWrap
        font.bold: true
        text: {
            if (!page.usable) return i18n("Not available")
            if (page.state === "listening") {
                const names = page.daemon.bridgeClients
                if (names.length === 0) return i18n("Ready: no web page is connected yet")
                return i18n("Ready: connected to %1", names.join(", "))
            }
            if (page.state === "failed") return i18n("Cannot start")
            return i18n("Off")
        }
    }
    Kirigami.InlineMessage {
        objectName: "bridgeErrorMessage"
        Layout.fillWidth: true
        visible: page.usable && page.state === "failed"
        type: Kirigami.MessageType.Error
        text: page.daemon.bridgeError
    }
    Kirigami.InlineMessage {
        objectName: "bridgeCertHint"
        Layout.fillWidth: true
        visible: page.usable && page.state === "listening"
        type: Kirigami.MessageType.Information
        text: i18n("Browsers must trust the bridge once: open %1, accept the security warning for this address, then reload your CAD page. The certificate was made on this computer and is only valid for the bridge.", page.daemon.bridgeUrl)
    }
    QQC2.Button {
        objectName: "openCertButton"
        text: i18n("Open the bridge address in the browser")
        icon.name: "internet-web-browser"
        enabled: page.usable && page.state === "listening"
        onClicked: Qt.openUrlExternally(page.daemon.bridgeUrl)
    }
    QQC2.Label {
        objectName: "openAppsNote"
        Layout.fillWidth: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
        wrapMode: Text.WordWrap
        opacity: 0.7
        text: i18n("Accept the certificate first (the button above, once in each browser), then open your CAD page. A page that was already open needs a reload.")
    }
    Flow {
        Layout.fillWidth: true
        spacing: Kirigami.Units.smallSpacing
        QQC2.Button {
            objectName: "openOnshapeButton"
            text: i18n("Open Onshape")
            icon.name: "internet-web-browser"
            onClicked: Qt.openUrlExternally("https://cad.onshape.com")
        }
        QQC2.Button {
            objectName: "openDriftLockButton"
            text: i18n("Open DRIFT//LOCK")
            icon.name: "applications-games"
            onClicked: Qt.openUrlExternally("https://driftlock.online")
        }
    }

    Kirigami.Separator { Layout.fillWidth: true }

    // ---- what the buttons do -------------------------------------------------------------------------------------
    QQC2.Label { text: i18n("What the buttons do"); font.bold: true }
    readonly property var appNames: Object.keys(daemon.bridgeCommands)
    readonly property var tree: appCombo.currentText !== "" ? (daemon.bridgeCommands[appCombo.currentText] || null) : null
    readonly property var setNames: tree ? tree.categories.map(c => c.name) : []
    property string chosenSet: ""
    readonly property string currentSet: setNames.indexOf(chosenSet) >= 0 ? chosenSet : (tree && setNames.indexOf(tree.activeSet) >= 0 ? tree.activeSet : (setNames.length > 0 ? setNames[0] : ""))
    // Every command of the application after the entry that means "no command": the current context's own first, with
    // plain labels, then the other contexts' as "Category: Label".
    readonly property var commandEntries: {
        const out = [{text: i18n("Reset the view (default)"), category: "", id: ""}]
        if (tree) {
            for (const c of tree.categories) if (c.name === currentSet) for (const cmd of c.commands) out.push({text: cmd.label, category: c.name, id: cmd.id})
            for (const c of tree.categories) if (c.name !== currentSet) for (const cmd of c.commands) out.push({text: c.name + ": " + cmd.label, category: c.name, id: cmd.id})
        }
        return out
    }
    function boundEntry(button) {
        const app = daemon.bridgeButtonBindings[appCombo.currentText]
        const ctx = app ? app[currentSet] : null
        const b = ctx ? ctx[String(button)] : null
        if (!b) return 0
        for (let i = 1; i < commandEntries.length; ++i)
            if (commandEntries[i].category === b.category && commandEntries[i].id === b.id) return i
        return 0
    }

    QQC2.Label {
        objectName: "buttonsHint"
        Layout.fillWidth: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
        visible: page.appNames.length === 0
        wrapMode: Text.WordWrap
        opacity: 0.7
        text: i18n("Open Onshape, or another web CAD, once with the bridge on. Its commands will appear here and you can choose what each button does. Until then every button resets the view.")
    }
    ColumnLayout {
        visible: page.appNames.length > 0
        spacing: Kirigami.Units.smallSpacing
        RowLayout {
            spacing: Kirigami.Units.largeSpacing
            QQC2.Label { text: i18n("Application"); Layout.preferredWidth: Kirigami.Units.gridUnit * 6 }
            QQC2.ComboBox {
                id: appCombo
                objectName: "buttonAppCombo"
                visible: page.appNames.length > 0
                Layout.fillWidth: true
                Layout.preferredWidth: Kirigami.Units.gridUnit * 12
                model: page.appNames
                onActivated: page.chosenSet = ""
            }
        }
        RowLayout {
            spacing: Kirigami.Units.largeSpacing
            QQC2.Label { text: i18n("When in"); Layout.preferredWidth: Kirigami.Units.gridUnit * 6 }
            QQC2.ComboBox {
                objectName: "buttonSetCombo"
                Layout.fillWidth: true
                Layout.preferredWidth: Kirigami.Units.gridUnit * 12
                model: page.setNames
                currentIndex: Math.max(0, page.setNames.indexOf(page.currentSet))
                onActivated: index => page.chosenSet = page.setNames[index]
            }
        }
        Repeater {
            objectName: "bridgeButtonRows"
            model: Math.min(page.buttonCount, 32)
            delegate: RowLayout {
                id: buttonRow
                required property int index
                spacing: Kirigami.Units.largeSpacing
                QQC2.Label { text: i18n("Button %1", buttonRow.index + 1); Layout.preferredWidth: Kirigami.Units.gridUnit * 6 }
                QQC2.ComboBox {
                    objectName: "buttonCommandCombo"
                    Layout.fillWidth: true
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 12
                    model: page.commandEntries.map(e => e.text)
                    currentIndex: page.boundEntry(buttonRow.index)
                    onActivated: i => {
                        if (i === 0) page.daemon.clearBridgeButton(appCombo.currentText, page.currentSet, buttonRow.index)
                        else page.daemon.setBridgeButton(appCombo.currentText, page.currentSet, buttonRow.index, page.commandEntries[i].category, page.commandEntries[i].id)
                    }
                }
            }
        }
        QQC2.Button {
            objectName: "useSuggestedButton"
            visible: page.daemon.bridgeSuggestedApps.indexOf(appCombo.currentText) >= 0
            text: i18n("Use the suggested buttons for %1", appCombo.currentText)
            icon.name: "edit-undo"
            onClicked: page.daemon.useSuggestedButtons(appCombo.currentText)
        }
        QQC2.Label {
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            wrapMode: Text.WordWrap
            opacity: 0.7
            text: i18n("Each context has its own buttons: sketching can do something different from modelling. A button with no command resets the view to the front. The suggested buttons put one useful command on button 1 of each context and leave button 2 resetting the view.")
        }
    }

    Kirigami.Separator { Layout.fillWidth: true }

    QQC2.Label { text: i18n("How fast the view moves"); font.bold: true }
    QQC2.Label {
        Layout.fillWidth: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
        wrapMode: Text.WordWrap
        opacity: 0.7
        text: i18n("Speeds already follow the size of your model. Turn these up or down to taste: 1 is as designed.")
    }
    component SpeedRow: RowLayout {
        id: speedRow
        property string label
        property string sliderName
        property real speed: 1
        signal chosen(real value)
        Layout.fillWidth: true
        spacing: Kirigami.Units.largeSpacing
        QQC2.Label { text: speedRow.label; Layout.preferredWidth: Kirigami.Units.gridUnit * 5 }
        QQC2.Slider {
            objectName: speedRow.sliderName
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 8
            enabled: page.usable
            from: 0.1
            to: 5
            stepSize: 0.05
            value: speedRow.speed
            onMoved: speedRow.chosen(value)
        }
        QQC2.Label { text: "×" + speedRow.speed.toFixed(2); Layout.preferredWidth: Kirigami.Units.gridUnit * 3 }
    }
    SpeedRow { label: i18n("Moving"); sliderName: "bridgePanSlider"; speed: page.daemon.bridgePanSpeed; onChosen: v => page.daemon.setBridgePanSpeed(v) }
    SpeedRow { label: i18n("Turning"); sliderName: "bridgeTurnSlider"; speed: page.daemon.bridgeTurnSpeed; onChosen: v => page.daemon.setBridgeTurnSpeed(v) }
    SpeedRow { label: i18n("Zooming"); sliderName: "bridgeZoomSlider"; speed: page.daemon.bridgeZoomSpeed; onChosen: v => page.daemon.setBridgeZoomSpeed(v) }
    QQC2.Button {
        objectName: "resetSpeedsButton"
        text: i18n("Reset speeds")
        icon.name: "edit-undo"
        enabled: page.usable
        onClicked: {
            page.daemon.setBridgePanSpeed(1)
            page.daemon.setBridgeTurnSpeed(1)
            page.daemon.setBridgeZoomSpeed(1)
        }
    }

    Kirigami.Separator { Layout.fillWidth: true }

    QQC2.Label { text: i18n("How the puck responds"); font.bold: true }
    QQC2.Label {
        Layout.fillWidth: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
        wrapMode: Text.WordWrap
        opacity: 0.7
        text: i18n("For browser CAD only (the Motion tab covers everything else), and on top of the Motion tab's own dead zone. The dead zone ignores small pushes and fades in smoothly past it. A curve above 1 makes small pushes gentler and big ones stronger, like 3Dconnexion's own driver; 1 is a straight line. A profile can set its own on the Profiles tab.")
    }
    component ResponseRow: RowLayout {
        id: responseRow
        property string label
        property string sliderName
        property real from: 0
        property real to: 1
        property real step: 0.1
        property real current: 0
        property int decimals: 1
        signal chosen(real value)
        Layout.fillWidth: true
        spacing: Kirigami.Units.largeSpacing
        QQC2.Label { text: responseRow.label; Layout.preferredWidth: Kirigami.Units.gridUnit * 5 }
        QQC2.Slider {
            objectName: responseRow.sliderName
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 8
            enabled: page.usable
            from: responseRow.from
            to: responseRow.to
            stepSize: responseRow.step
            value: responseRow.current
            onMoved: responseRow.chosen(value)
        }
        QQC2.Label { text: responseRow.current.toFixed(responseRow.decimals); Layout.preferredWidth: Kirigami.Units.gridUnit * 3 }
    }
    ResponseRow { label: i18n("Dead zone"); sliderName: "bridgeDeadZoneSlider"; from: 0; to: 100; step: 1; decimals: 0; current: page.daemon.bridgeDeadZone; onChosen: v => page.daemon.setBridgeDeadZone(v) }
    ResponseRow { label: i18n("Curve"); sliderName: "bridgeCurveSlider"; from: 0.5; to: 3; step: 0.05; decimals: 2; current: page.daemon.bridgeCurve; onChosen: v => page.daemon.setBridgeCurve(v) }
    QQC2.Button {
        objectName: "resetResponseButton"
        text: i18n("Reset response")
        icon.name: "edit-undo"
        enabled: page.usable
        onClicked: {
            page.daemon.setBridgeDeadZone(0)
            page.daemon.setBridgeCurve(1)
        }
    }

    Kirigami.Separator { Layout.fillWidth: true }

    QQC2.Button {
        id: allowedToggle
        objectName: "allowedToggle"
        checkable: true
        flat: true
        icon.name: checked ? "arrow-down" : "arrow-right"
        text: i18n("Allowed websites and applications")
    }
    ColumnLayout {
        visible: allowedToggle.checked
        Layout.fillWidth: true
        spacing: page.spacing
        QQC2.Label { text: i18n("Websites allowed to connect"); font.bold: true }
        StringListEditor {
            objectName: "originsEditor"
            Layout.fillWidth: true
            enabled: page.usable
            model: page.daemon.bridgeAllowedOrigins
            placeholder: i18n("https://cad.example.com")
            check: page.validOrigin
            onListEdited: list => page.daemon.setBridgeAllowedOrigins(list)
        }

        QQC2.Label { text: i18n("Applications allowed to be driven"); font.bold: true }
        QQC2.Label {
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            wrapMode: Text.WordWrap
            opacity: 0.7
            text: i18n("The name a web page gives itself when it asks for the 3D mouse.")
        }
        StringListEditor {
            objectName: "clientsEditor"
            Layout.fillWidth: true
            enabled: page.usable
            maxLength: 64
            model: page.daemon.bridgeAllowedClients
            placeholder: i18n("Application name")
            onListEdited: list => page.daemon.setBridgeAllowedClients(list)
        }

        RowLayout {
            QQC2.Button {
                objectName: "restoreAllowedButton"
                text: i18n("Restore the default lists")
                icon.name: "edit-undo"
                enabled: page.usable
                onClicked: page.daemon.resetBridgeAllowed()
            }
        }
        QQC2.Label {
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            wrapMode: Text.WordWrap
            opacity: 0.7
            text: i18n("Pages from a website that is removed are disconnected at once.")
        }
    }
}
