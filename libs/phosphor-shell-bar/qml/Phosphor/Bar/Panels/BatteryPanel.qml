// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQml
import Phosphor.Design as Design
import Phosphor.Service.UPower
import "DesignIcons.js" as DesignIcons
import Phosphor.Widgets

QuickDetailFrame {
    id: root
    title: i18n("Battery")
    property var controller: null
    property var serviceHost: null
    property var deviceModel: devices
    signal panelRequested(string panel)
    readonly property var resolvedPowerService: reading.service
    readonly property bool canSavePower: controller !== null && controller.powerAvailable && controller.powerProfiles.indexOf("power-saver") >= 0
    BatteryReading {
        id: reading
        serviceHost: root.serviceHost
    }
    UPowerDeviceModel {
        id: devices
        host: root.serviceHost === null ? reading.service : null
    }
    // The objects of the model. The rows need the names, and the model gives them no order.
    Instantiator {
        id: source
        model: root.deviceModel
        delegate: QtObject {
            required property var device
        }
        onObjectAdded: Qt.callLater(root._readDevices)
        onObjectRemoved: Qt.callLater(root._readDevices)
    }
    property var _devices: []
    function _readDevices(): void {
        const result = [];
        for (let i = 0; i < source.count; ++i) {
            const device = source.objectAt(i)?.device;
            if (device)
                result.push(device);
        }
        root._devices = result;
    }
    // The batteries of the computer come first, and then the devices in the order of their names. sort() does not keep
    // the order of equal ones, so the path decides.
    readonly property var _sortedDevices: root._devices.filter(device => device).sort((a, b) => Number(b.isLaptopBattery) - Number(a.isLaptopBattery) || NameOrder.compare(root.deviceName(a), root.deviceName(b)) || (a.nativePath < b.nativePath ? -1 : a.nativePath > b.nativePath ? 1 : 0))
    ListModel {
        id: deviceRows
    }
    on_SortedDevicesChanged: ListRows.sync(deviceRows, "device", root._sortedDevices)
    function deviceName(device): string {
        return device && device.model ? device.model : device && device.isLaptopBattery ? i18n("System battery") : i18n("Connected device");
    }
    // The kind of the device gives the icon. UPower names only a battery icon for each of them.
    function deviceIcon(device): string {
        switch (device?.type) {
        case UPowerDevice.Headset:
        case UPowerDevice.Headphones:
            return "headphones";
        case UPowerDevice.Speakers:
        case UPowerDevice.OtherAudio:
            return "volume";
        case UPowerDevice.MediaPlayer:
            return "music";
        case UPowerDevice.Keyboard:
            return "keyboard";
        case UPowerDevice.Mouse:
        case UPowerDevice.Touchpad:
        case UPowerDevice.Tablet:
        case UPowerDevice.Pen:
            return "mouse";
        case UPowerDevice.Phone:
        case UPowerDevice.Pda:
            return "phone";
        case UPowerDevice.GamingInput:
            return "game";
        case UPowerDevice.Monitor:
        case UPowerDevice.Computer:
        case UPowerDevice.Video:
            return "screen";
        case UPowerDevice.Camera:
            return "camera";
        }
        return DesignIcons.named(device?.model, device?.state === UPowerDevice.Charging ? "batteryCharging" : "battery");
    }
    function stateLine(device): string {
        if (!device)
            return "";
        if (device.state === UPowerDevice.Charging)
            return device.timeToFull > 0 ? i18n("Charging, %1 until full").arg(reading.duration(device.timeToFull)) : i18n("Charging. Calculating time until full.");
        if (device.state === UPowerDevice.Discharging)
            return device.timeToEmpty > 0 ? i18n("%1 remaining").arg(reading.duration(device.timeToEmpty)) : i18n("On battery. Calculating time remaining.");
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
        text: reading.available ? "" : reading.pending ? i18n("The battery service starts.") : i18n("The battery service does not run.")
        Design.PushButton {
            visible: !reading.pending
            text: i18n("Try again")
            onClicked: if (root.resolvedPowerService)
                root.resolvedPowerService.refresh()
        }
    }
    PanelMessage {
        objectName: "batteryAbsent"
        text: reading.available && !reading.present ? i18n("This computer has no battery.") : ""
    }
    PanelMessage {
        objectName: "batteryLow"
        kind: "warning"
        text: reading.low ? root.canSavePower ? i18n("Battery is low. Connect a charger or use Power saver.") : i18n("Battery is low. Connect a charger.") : ""
        Design.PushButton {
            objectName: "batteryPowerSaver"
            visible: reading.low && root.canSavePower && root.controller.powerProfile !== "power-saver"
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
        visible: reading.present
        bigTitle: true
        title: reading.validCharge ? i18n("%1%").arg(reading.percentage) : i18n("Charge unknown")
        // The time that is left, or the state when the time is not known.
        value: reading.time
        description: reading.time !== "" ? "" : root.stateLine(reading.display)
        icon: reading.charging ? "batteryCharging" : "battery"
        status: reading.charging ? i18n("Charging") : reading.low ? i18n("Low battery") : root.resolvedPowerService && root.resolvedPowerService.onBattery ? i18n("On battery") : i18n("Connected to power")
        iconColor: reading.low ? Design.Theme.warning : Design.Theme.muted
        Design.Meter {
            objectName: "batteryChargeLevel"
            width: parent.width
            value: reading.percentage / 100
            color: reading.low ? Design.Theme.warning : reading.charging ? Design.Theme.success : Design.Theme.accent
            Accessible.role: Accessible.ProgressBar
            Accessible.name: reading.validCharge ? i18np("Battery charge %n percent", "Battery charge %n percent", reading.percentage) : i18n("Battery charge unknown")
        }
        Column {
            width: parent.width
            spacing: Design.Metrics.space4
            PanelFact {
                visible: reading.display !== null && reading.display.healthPercentage > 0
                label: i18n("Battery health")
                value: reading.display ? i18n("%1% of design capacity").arg(Math.round(reading.display.healthPercentage)) : ""
            }
            PanelFact {
                visible: reading.display !== null && reading.display.energyRate > 0
                label: reading.charging ? i18n("Charging rate") : i18n("Power draw")
                value: reading.display ? i18n("%1 W").arg(reading.display.energyRate.toFixed(1)) : ""
            }
            PanelFact {
                visible: reading.display !== null && reading.display.energyCapacity > 0
                label: i18n("Energy remaining")
                value: reading.display ? i18n("%1 of %2 Wh").arg(reading.display.energy.toFixed(1)).arg(reading.display.energyCapacity.toFixed(1)) : ""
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
        readonly property bool showInternal: internalCount > 1 || !reading.present
        readonly property int shown: count("external") + (showInternal ? internalCount : 0)
        visible: reading.available && shown > 0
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
                model: deviceRows
                delegate: PanelRow {
                    id: deviceRow
                    required property var device
                    readonly property bool present: device !== null && device.isPresent && device.type !== UPowerDevice.LinePower
                    readonly property bool internal: present && device.isLaptopBattery
                    readonly property bool external: present && !device.isLaptopBattery
                    property bool open: false
                    visible: external || internal && deviceSection.showInternal
                    text: root.deviceName(device)
                    description: root.stateLine(device)
                    icon: root.deviceIcon(device)
                    value: device && Number.isFinite(device.percentage) ? i18n("%1%").arg(Math.round(device.percentage)) : ""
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
                            value: deviceRow.device ? i18n("%1%").arg(Math.round(deviceRow.device.healthPercentage)) : ""
                        }
                    }
                }
            }
        }
    }
}
