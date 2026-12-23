// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

QuickDetailFrame {
    id: root
    required property var controller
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
        Repeater {
            id: choices
            model: root.supportedProfiles
            delegate: PanelRow {
                required property string modelData
                required property int index
                objectName: "powerProfile-" + modelData
                text: root.profiles[modelData].title
                icon: root.profiles[modelData].icon
                radio: true
                selected: root.controller.powerProfile === modelData
                enabled: !root.controller.powerPending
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
        objectName: "powerBatteryDetails"
        text: i18n("Battery details")
        icon: "battery"
        onClicked: root.panelRequested("battery")
    }
}
