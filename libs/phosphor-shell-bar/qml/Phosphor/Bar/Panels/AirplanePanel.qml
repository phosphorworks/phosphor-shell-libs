// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Widgets

QuickDetailFrame {
    id: root
    required property var controller
    title: i18n("Airplane mode")
    headerAction: Component {
        DetailSwitch {
            objectName: "airplaneToggle"
            on: root.controller.enabled
            enabled: root.controller.available && !root.controller.pending
            Accessible.name: i18n("Airplane mode")
            onClicked: root.controller.setEnabled(!on)
        }
    }

    PanelMessage {
        objectName: "airplaneError"
        kind: "error"
        text: root.controller.error
    }
    PanelMessage {
        objectName: "airplaneUnavailable"
        text: root.controller.available ? "" : i18n("This computer has no wireless radio.")
        Design.PushButton {
            text: i18n("Try again")
            onClicked: root.controller.refresh()
        }
    }
    Design.PushButton {
        objectName: "airplaneRestore"
        visible: root.controller.restoreAvailable
        text: i18n("Restore previous radio settings")
        enabled: !root.controller.pending
        onClicked: root.controller.restoreRadios()
    }
    Column {
        visible: root.controller.available
        width: parent.width
        PanelRow {
            objectName: "airplaneWifi"
            text: i18n("Wi-Fi")
            description: root.controller.wifiAvailable && !root.controller.wifiHardwareEnabled ? i18n("A switch on the computer turns Wi-Fi off.") : root.controller.enabled ? i18n("Turning on exits airplane mode.") : ""
            icon: root.controller.wifiEnabled ? "wifi" : "wifiOff"
            selected: root.controller.wifiEnabled
            checkable: true
            visible: root.controller.wifiAvailable
            enabled: root.controller.wifiHardwareEnabled && !root.controller.pending
            onClicked: root.controller.setWifiEnabled(!root.controller.wifiEnabled)
        }
        PanelRow {
            objectName: "airplaneBluetooth"
            text: i18n("Bluetooth")
            icon: "bluetooth"
            selected: root.controller.bluetoothEnabled
            checkable: true
            visible: root.controller.bluetoothAvailable
            enabled: !root.controller.pending
            onClicked: root.controller.setBluetoothEnabled(!root.controller.bluetoothEnabled)
        }
        PanelRow {
            objectName: "airplaneMobileBroadband"
            visible: root.controller.wwanAvailable
            text: i18n("Mobile broadband")
            description: !root.controller.wwanHardwareEnabled ? i18n("A switch on the computer turns mobile broadband off.") : root.controller.enabled ? i18n("Turning on exits airplane mode.") : ""
            icon: "network"
            selected: root.controller.wwanEnabled
            checkable: true
            enabled: root.controller.wwanHardwareEnabled && !root.controller.pending
            onClicked: root.controller.setWwanEnabled(!root.controller.wwanEnabled)
        }
    }
}
