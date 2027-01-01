// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Widgets

QuickDetailFrame {
    id: root
    required property var controller
    property var serviceHost: null
    signal panelRequested(string panelId)
    title: i18n("Power")
    readonly property var profiles: ({
            "power-saver": {
                title: i18n("Power saver"),
                icon: "leaf"
            },
            "balanced": {
                title: i18n("Balanced"),
                icon: "tune"
            },
            "performance": {
                title: i18n("Performance"),
                icon: "bolt"
            }
        })
    readonly property var supportedProfiles: controller.powerProfiles.filter(id => root.profiles[id] !== undefined)

    BatteryReading {
        id: battery
        serviceHost: root.serviceHost
    }
    // The level of the battery, and the time that is left.
    Item {
        objectName: "powerBattery"
        visible: battery.validCharge
        x: Design.Metrics.padRow
        width: parent.width - 2 * x
        implicitHeight: Math.max(Design.Metrics.lineBody, level.implicitHeight)
        Accessible.role: Accessible.StaticText
        Accessible.name: [i18np("Battery charge %n percent", "Battery charge %n percent", battery.percentage), battery.time].filter(part => part !== "").join(", ")
        Row {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            spacing: Design.Metrics.space12
            Design.Icon {
                id: cell
                anchors.verticalCenter: parent.verticalCenter
                name: battery.charging ? "batteryCharging" : "battery"
                color: battery.low ? Design.Theme.warning : Design.Theme.muted
            }
            Design.Meter {
                objectName: "powerBatteryLevel"
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - cell.width - level.width - parent.spacing * 2 - (time.visible ? time.width + parent.spacing : 0)
                value: battery.percentage / 100
                color: battery.low ? Design.Theme.warning : battery.charging ? Design.Theme.success : Design.Theme.accent
            }
            DetailText {
                id: level
                anchors.verticalCenter: parent.verticalCenter
                text: i18n("%1%").arg(battery.percentage)
                size: Design.Metrics.textLabel
                font.family: Design.Metrics.fontMono
                Accessible.ignored: true
            }
            DetailText {
                id: time
                anchors.verticalCenter: parent.verticalCenter
                visible: battery.time !== ""
                text: battery.time
                muted: true
                size: Design.Metrics.textLabel
                Accessible.ignored: true
            }
        }
    }
    PanelMessage {
        objectName: "powerError"
        kind: "error"
        text: root.controller.powerError
    }
    PanelMessage {
        objectName: "powerUnavailable"
        text: root.controller.powerAvailable ? "" : i18n("The power service does not run.")
        Design.PushButton {
            text: i18n("Try again")
            onClicked: root.controller.refreshPower()
        }
    }
    PanelMessage {
        objectName: "powerDegraded"
        kind: "warning"
        text: !root.controller.powerAvailable || !root.controller.performanceDegraded ? "" : root.controller.performanceDegraded === "high-operating-temperature" ? i18n("Performance is reduced while the device is warm.") : root.controller.performanceDegraded === "lap-detected" ? i18n("Performance is reduced while the device is on your lap.") : i18n("The device limits performance.")
    }
    Column {
        visible: root.controller.powerAvailable
        width: parent.width
        Accessible.role: Accessible.Grouping
        Accessible.name: i18n("Power profile")
        KeyedRepeater {
            id: choices
            entries: root.supportedProfiles
            keyOf: profile => profile
            fallback: details
            delegate: PanelRow {
                required property string key
                readonly property string modelData: choices.entryOf(key) ?? ""
                required property int index
                objectName: "powerProfile-" + modelData
                text: root.profiles[modelData].title
                icon: root.profiles[modelData].icon
                radio: true
                selected: root.controller.powerProfile === modelData
                // A hidden row that is enabled would keep the focus and its keys.
                enabled: root.controller.powerAvailable && !root.controller.powerPending
                onClicked: root.controller.setPowerProfile(modelData)
                Keys.onUpPressed: event => {
                    if (index > 0)
                        choices.itemAt(index - 1).forceActiveFocus(Qt.BacktabFocusReason);
                    event.accepted = true;
                }
                Keys.onDownPressed: event => {
                    if (index + 1 < choices.count)
                        choices.itemAt(index + 1).forceActiveFocus(Qt.TabFocusReason);
                    event.accepted = true;
                }
            }
        }
    }
    PanelRow {
        id: details
        objectName: "powerBatteryDetails"
        text: i18n("Battery details")
        value: battery.validCharge ? i18n("%1%").arg(battery.percentage) : ""
        icon: "battery"
        onClicked: root.panelRequested("battery")
    }
}
