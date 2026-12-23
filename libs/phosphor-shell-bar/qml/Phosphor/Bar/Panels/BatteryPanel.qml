// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQml.Models
import Phosphor.Design as Design
import Phosphor.Service.UPower
import "DesignIcons.js" as DesignIcons

QuickDetailFrame {
    id: root
    title: i18n("Battery")
    property var controller: null
    property var serviceHost: null
    property var deviceModel: devices
    signal panelRequested(string panel)
    readonly property var resolvedPowerService: serviceHost || localService.object
    readonly property bool serviceAvailable: !!resolvedPowerService && resolvedPowerService.available
    readonly property bool servicePending: !!resolvedPowerService && resolvedPowerService.pending
    readonly property var display: resolvedPowerService ? resolvedPowerService.displayDevice : null
    readonly property bool present: serviceAvailable && display !== null && display.isPresent
    readonly property bool validCharge: present && Number.isFinite(display.percentage)
    readonly property int percentage: validCharge ? Math.round(Math.max(0, Math.min(100, display.percentage))) : 0
    readonly property bool charging: present && display.state === UPowerDevice.Charging
    readonly property bool low: validCharge && percentage <= 15 && display.state === UPowerDevice.Discharging
    readonly property bool canSavePower: controller !== null && controller.powerAvailable && controller.powerProfiles.indexOf("power-saver") >= 0
    Instantiator {
        id: localService
        active: root.serviceHost === null
        delegate: UPowerHost {}
    }
    UPowerDeviceModel {
        id: devices
        host: root.serviceHost === null ? localService.object : null
    }
    function duration(seconds): string {
        const minutes = Math.max(1, Math.round(seconds / 60));
        const hours = Math.floor(minutes / 60);
        return hours > 0 ? i18n("%1 h %2 min").arg(hours).arg(minutes % 60) : i18n("%1 min").arg(minutes);
    }
    function stateLine(device): string {
        if (!device)
            return "";
        if (device.state === UPowerDevice.Charging)
            return device.timeToFull > 0 ? i18n("Charging, %1 until full").arg(root.duration(device.timeToFull)) : i18n("Charging. Calculating time until full.");
        if (device.state === UPowerDevice.Discharging)
            return device.timeToEmpty > 0 ? i18n("%1 remaining").arg(root.duration(device.timeToEmpty)) : i18n("On battery. Calculating time remaining.");
        if (device.state === UPowerDevice.FullyCharged)
            return i18n("Fully charged");
        if (device.state === UPowerDevice.Empty)
            return i18n("Battery empty");
        if (device.state === UPowerDevice.PendingCharge)
            return i18n("Connected to power. Waiting to charge.");
        if (device.state === UPowerDevice.PendingDischarge)
            return i18n("Waiting to use battery power");
        return i18n("Battery status unavailable");
    }
    PanelMessage {
        objectName: "batteryUnavailable"
        text: root.serviceAvailable ? "" : root.servicePending ? i18n("The battery service starts.") : i18n("The battery service does not run.")
        Design.PushButton {
            visible: !root.servicePending
            text: i18n("Try again")
            onClicked: if (root.resolvedPowerService)
                root.resolvedPowerService.refresh()
        }
    }
    PanelMessage {
        objectName: "batteryAbsent"
        text: root.serviceAvailable && !root.present ? i18n("This computer has no battery.") : ""
    }
    PanelMessage {
        objectName: "batteryLow"
        kind: "warning"
        text: root.low ? root.canSavePower ? i18n("Battery is low. Connect a charger or use Power saver.") : i18n("Battery is low. Connect a charger.") : ""
        Design.PushButton {
            objectName: "batteryPowerSaver"
            visible: root.low && root.canSavePower && root.controller.powerProfile !== "power-saver"
            text: i18n("Use Power saver")
            enabled: root.canSavePower && !root.controller.powerPending
            onClicked: root.controller.setPowerProfile("power-saver")
        }
    }
    PanelMessage {
        objectName: "batteryPowerError"
        kind: "error"
        text: root.controller ? root.controller.powerError : ""
    }
    PanelCard {
        objectName: "batteryCharge"
        visible: root.present
        bigTitle: true
        title: root.validCharge ? i18n("%1 %").arg(root.percentage) : i18n("Charge unknown")
        // The time that is left, or the state when the time is not known.
        readonly property real seconds: !root.present ? 0 : root.charging ? root.display.timeToFull : root.display.state === UPowerDevice.Discharging ? root.display.timeToEmpty : 0
        value: seconds <= 0 ? "" : root.charging ? i18n("Full in %1").arg(root.duration(seconds)) : root.duration(seconds)
        description: seconds > 0 ? "" : root.stateLine(root.display)
        icon: root.charging ? "batteryCharging" : "battery"
        status: root.charging ? i18n("Charging") : root.low ? i18n("Low battery") : root.resolvedPowerService && root.resolvedPowerService.onBattery ? i18n("On battery") : i18n("Connected to power")
        iconColor: root.low ? Design.Theme.warning : Design.Theme.muted
        Design.Meter {
            width: parent.width
            value: root.percentage / 100
            color: root.low ? Design.Theme.warning : root.charging ? Design.Theme.success : Design.Theme.accent
            Accessible.role: Accessible.ProgressBar
            Accessible.name: root.validCharge ? i18n("Battery charge %1 percent").arg(root.percentage) : i18n("Battery charge unknown")
        }
        Column {
            width: parent.width
            spacing: Design.Metrics.space4
            PanelFact {
                visible: root.display !== null && root.display.healthPercentage > 0
                label: i18n("Battery health")
                value: root.display ? i18n("%1 % of design capacity").arg(Math.round(root.display.healthPercentage)) : ""
            }
            PanelFact {
                visible: root.display !== null && root.display.energyRate > 0
                label: root.charging ? i18n("Charging rate") : i18n("Power draw")
                value: root.display ? i18n("%1 W").arg(root.display.energyRate.toFixed(1)) : ""
            }
            PanelFact {
                visible: root.display !== null && root.display.energyCapacity > 0
                label: i18n("Energy remaining")
                value: root.display ? i18n("%1 of %2 Wh").arg(root.display.energy.toFixed(1)).arg(root.display.energyCapacity.toFixed(1)) : ""
            }
        }
    }
    PanelRow {
        objectName: "batteryPowerProfile"
        visible: root.controller !== null && root.controller.powerAvailable
        readonly property string profile: root.controller ? root.controller.powerProfile : ""
        text: i18n("Power profile")
        value: profile === "power-saver" ? i18n("Power saver") : profile === "performance" ? i18n("Performance") : i18n("Balanced")
        icon: profile === "power-saver" ? "leaf" : profile === "performance" ? "bolt" : "tune"
        onClicked: root.panelRequested("power")
    }
    // The batteries of the devices, and each battery of a computer with two.
    Column {
        id: deviceSection
        objectName: "batteryDevices"
        function count(kind: string): int {
            let total = 0;
            for (const row of deviceColumn.children)
                total += row[kind] === true ? 1 : 0;
            return total;
        }
        readonly property int internalCount: count("internal")
        // The one battery of a computer is the card above.
        readonly property bool showInternal: internalCount > 1 || !root.present
        readonly property int shown: count("external") + (showInternal ? internalCount : 0)
        visible: root.serviceAvailable && shown > 0
        width: parent.width
        spacing: Design.Metrics.space2
        DetailText {
            x: Design.Metrics.padRow
            text: deviceSection.showInternal && deviceSection.internalCount > 0 ? i18n("Batteries and devices") : i18n("Connected devices")
            muted: true
            size: Design.Metrics.textCaption
            font.weight: Design.Metrics.weightStrong
        }
        Column {
            id: deviceColumn
            width: parent.width
            Repeater {
                model: root.deviceModel
                delegate: PanelRow {
                    id: deviceRow
                    required property var device
                    readonly property bool present: device !== null && device.isPresent && device.type !== UPowerDevice.LinePower
                    readonly property bool internal: present && device.isLaptopBattery
                    readonly property bool external: present && !device.isLaptopBattery
                    property bool open: false
                    visible: external || internal && deviceSection.showInternal
                    text: device && device.model ? device.model : device && device.isLaptopBattery ? i18n("System battery") : i18n("Connected device")
                    description: root.stateLine(device)
                    icon: DesignIcons.named((device?.iconName ?? "") + " " + text, device?.state === UPowerDevice.Charging ? "batteryCharging" : "battery")
                    value: device && Number.isFinite(device.percentage) ? i18n("%1 %").arg(Math.round(device.percentage)) : ""
                    onClicked: open = !open
                    PanelExtra {
                        shown: deviceRow.open
                        spacing: Design.Metrics.space4
                        DetailText {
                            width: parent.width
                            text: root.stateLine(deviceRow.device)
                            muted: true
                            size: Design.Metrics.textLabel
                        }
                        PanelFact {
                            visible: deviceRow.device !== null && deviceRow.device.healthPercentage > 0
                            label: i18n("Battery health")
                            value: deviceRow.device ? i18n("%1 %").arg(Math.round(deviceRow.device.healthPercentage)) : ""
                        }
                    }
                }
            }
        }
    }
}
