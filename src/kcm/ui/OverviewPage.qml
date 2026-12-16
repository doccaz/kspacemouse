// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Where things stand at a glance (device, daemon, profile, bridge, button actions) and a way into every other tab.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: page

    required property var daemon // DaemonLink
    required property var model  // SettingsModel
    property string version: ""
    /// Asks the module to show another tab (the numbers are the tab bar's).
    signal openTab(int index)

    spacing: Kirigami.Units.largeSpacing

    QQC2.Label {
        Layout.fillWidth: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
        wrapMode: Text.WordWrap
        text: i18n("Your 3Dconnexion SpaceMouse on KDE Plasma: how it is doing, and where to change what it does.")
    }

    Kirigami.Heading { level: 3; text: i18n("Status") }
    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: Kirigami.Units.largeSpacing
        rowSpacing: Kirigami.Units.smallSpacing

        Kirigami.Icon {
            source: page.model.hasDevice ? "emblem-ok-symbolic" : "dialog-warning-symbolic"
            Layout.preferredWidth: Kirigami.Units.iconSizes.small
            Layout.preferredHeight: Kirigami.Units.iconSizes.small
        }
        QQC2.Label {
            objectName: "overviewDevice"
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            wrapMode: Text.WordWrap
            text: page.model.hasDevice ? i18n("Device: %1", page.model.deviceName)
                                       : i18n("No device found. Is the device connected and spacenavd running?")
        }

        Kirigami.Icon {
            source: page.daemon.running ? "emblem-ok-symbolic" : "dialog-warning-symbolic"
            Layout.preferredWidth: Kirigami.Units.iconSizes.small
            Layout.preferredHeight: Kirigami.Units.iconSizes.small
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            QQC2.Label {
                objectName: "overviewDaemon"
                Layout.fillWidth: true
                text: page.daemon.running ? i18n("Tray daemon: running") : i18n("Tray daemon: not running")
            }
            QQC2.Label {
                objectName: "overviewDaemonHint"
                Layout.fillWidth: true
                Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                visible: !page.daemon.running
                wrapMode: Text.WordWrap
                opacity: 0.7
                text: i18n("It applies profiles, runs button actions and hosts the browser bridge. Start it with: systemctl --user enable --now kspacemouse-daemon.service")
            }
            QQC2.Button {
                objectName: "overviewStartDaemon"
                visible: !page.daemon.running
                icon.name: "media-playback-start-symbolic"
                text: i18n("Start daemon")
                onClicked: page.daemon.startDaemon()
            }
            CopyCommandButton {
                objectName: "overviewCopyDaemonCommand"
                visible: !page.daemon.running
                command: "systemctl --user enable --now kspacemouse-daemon.service"
            }
        }

        Kirigami.Icon {
            source: "view-list-details-symbolic"
            Layout.preferredWidth: Kirigami.Units.iconSizes.small
            Layout.preferredHeight: Kirigami.Units.iconSizes.small
        }
        QQC2.Label {
            objectName: "overviewProfile"
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            wrapMode: Text.WordWrap
            text: !page.daemon.running ? i18n("Profile: needs the daemon")
                : page.daemon.activeProfile !== "" ? i18n("Active profile: %1", page.daemon.activeProfile)
                : i18n("No profile is active: none matches the focused window")
        }

        Kirigami.Icon {
            source: "internet-web-browser-symbolic"
            Layout.preferredWidth: Kirigami.Units.iconSizes.small
            Layout.preferredHeight: Kirigami.Units.iconSizes.small
        }
        QQC2.Label {
            objectName: "overviewBridge"
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            wrapMode: Text.WordWrap
            text: page.daemon.bridgeState === "unavailable" ? i18n("Browser CAD bridge: needs the daemon")
                : page.daemon.bridgeState === "off" ? i18n("Browser CAD bridge: off (switch it on in the Bridge tab)")
                : page.daemon.bridgeState === "failed" ? i18n("Browser CAD bridge: failed. See the Bridge tab")
                : page.daemon.bridgeActiveClients > 0 ? i18np("Browser CAD bridge: driving %1 page", "Browser CAD bridge: driving %1 pages", page.daemon.bridgeActiveClients)
                : i18n("Browser CAD bridge: on, waiting for a page")
        }

        Kirigami.Icon {
            source: "input-keyboard-symbolic"
            Layout.preferredWidth: Kirigami.Units.iconSizes.small
            Layout.preferredHeight: Kirigami.Units.iconSizes.small
        }
        QQC2.Label {
            objectName: "overviewActions"
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 10
            wrapMode: Text.WordWrap
            text: !page.daemon.running ? i18n("Button actions: need the daemon")
                : page.daemon.actionsAvailable ? i18n("Button actions: ready")
                : page.daemon.actionsError !== "" ? i18n("Button actions: %1", page.daemon.actionsError)
                : i18n("Button actions: not available (this daemon has no action engine)")
        }
    }

    Kirigami.Heading { level: 3; text: i18n("Where to next") }
    GridLayout {
        Layout.fillWidth: true
        columns: 3
        columnSpacing: Kirigami.Units.smallSpacing
        rowSpacing: Kirigami.Units.smallSpacing
        QQC2.Button { objectName: "overviewGoTest"; Layout.fillWidth: true; icon.name: "games-config-options"; text: i18n("Test the device"); onClicked: page.openTab(1) }
        QQC2.Button { objectName: "overviewGoMotion"; Layout.fillWidth: true; icon.name: "configure"; text: i18n("Adjust motion"); onClicked: page.openTab(3) }
        QQC2.Button { objectName: "overviewGoButtons"; Layout.fillWidth: true; icon.name: "input-mouse"; text: i18n("Buttons"); onClicked: page.openTab(4) }
        QQC2.Button { objectName: "overviewGoProfiles"; Layout.fillWidth: true; icon.name: "view-list-details"; text: i18n("Per-application profiles"); onClicked: page.openTab(5) }
        QQC2.Button { objectName: "overviewGoActions"; Layout.fillWidth: true; icon.name: "input-keyboard"; text: i18n("Button actions"); onClicked: page.openTab(8) }
        QQC2.Button { objectName: "overviewGoBridge"; Layout.fillWidth: true; icon.name: "internet-web-browser"; text: i18n("Browser CAD"); onClicked: page.openTab(7) }
    }

    QQC2.Label {
        objectName: "overviewVersion"
        Layout.fillWidth: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
        opacity: 0.7
        wrapMode: Text.WordWrap
        textFormat: Text.StyledText
        text: i18n("kspacemouse %1, free software under the GPL-2.0 or GPL-3.0. Source, documentation and bug reports: <a href=\"https://github.com/doccaz/kspacemouse\">github.com/doccaz/kspacemouse</a>", page.version)
        onLinkActivated: link => Qt.openUrlExternally(link)
    }
}
