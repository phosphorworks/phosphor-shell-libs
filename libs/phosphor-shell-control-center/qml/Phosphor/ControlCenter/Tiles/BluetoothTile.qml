// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.ControlCenter.BluetoothTile, the Bluetooth power toggle.
//
// Owns a BluetoothHost and drives the `powered` property of all adapters.
// Bluetooth is on when one adapter is on. The detail view changes one
// adapter, which is why this tile carries a chevron.
//
// The host is inert without a bus (no bluetoothd → empty lists, no
// crash), so a box with the daemon stopped shows a dimmed tile rather
// than an error.

import QtQuick
import Phosphor.ControlCenter
import Phosphor.Service.Bluetooth

Tile {
    id: root

    // A test gives a host of its own.
    property var serviceHost: bluetoothHost
    readonly property var host: root.serviceHost

    BluetoothHost {
        id: bluetoothHost
    }

    // Bumped whenever the adapter set changes, and read by the binding
    // below purely so the binding re-evaluates.
    //
    // `adapterAt()` is a plain function call that tracks no dependency.
    // The count alone does not tell that one adapter took the place of
    // another.
    property int _adapterRevision: 0

    readonly property var _adapters: {
        // Referenced so the binding re-runs on a swap; the value is unused.
        void root._adapterRevision;
        const adapters = [];
        for (let i = 0; i < host.adapterCount; ++i) {
            const adapter = host.adapterAt(i);
            if (adapter)
                adapters.push(adapter);
        }
        return adapters;
    }

    readonly property bool _powered: root._adapters.some(adapter => adapter.powered)

    readonly property var _connected: {
        void root._adapterRevision;
        const devices = [];
        for (let i = 0; i < root.host.deviceCount; ++i) {
            const device = root.host.deviceAt(i);
            if (device && device.connected)
                devices.push(device);
        }
        return devices;
    }

    Connections {
        target: root.host

        function onAdapterAdded(adapter: var): void {
            root._adapterRevision++;
        }

        function onAdapterRemoved(adapter: var): void {
            root._adapterRevision++;
        }
    }

    iconName: "bluetooth"
    label: qsTr("Bluetooth")
    // Drills into the bar's bluetooth panel, the same surface the bluetooth
    // chip opens, instead of a second view of the same service.
    detailPanelId: "bluetooth"
    detailLabel: qsTr("Devices")
    readonly property var _names: root._powered ? root._connected.map(device => device.alias || device.name || device.address) : []
    // The first device. The tooltip has the names of all of them.
    value: root._names[0] ?? ""
    sublabel: !root._powered ? qsTr("Off") : root._names.length > 0 ? qsTr("Connected to %1").arg(root._names.join(", ")) : qsTr("On")
    active: root._powered
    // No adapter means nothing to power on.
    available: root._adapters.length > 0
    onToggled: {
        if (root._adapters.length === 0)
            return;
        const enable = !root._powered;
        if (root.isHostSwitched) {
            root.changeRequested(enable);
            return;
        }
        for (const adapter of root._adapters)
            adapter.setPowered(enable);
    }
}
