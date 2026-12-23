// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.ControlCenter.BluetoothTile, the Bluetooth power toggle.
//
// Owns a BluetoothHost and drives the FIRST adapter's `powered` property.
// Most machines have exactly one; a second adapter needs the detail view
// to pick between them, which is why this tile carries a chevron.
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
    // `adapterAt(0)` is a plain function call that tracks no dependency,
    // and pairing it with `adapterCount` alone does not fix that: a
    // bluetoothd restart that lands on the same number of adapters
    // replaces every adapter object without moving the count, and a
    // count-gated binding would stay pinned to an adapter owned by the
    // destroyed connection. Same failure the bar's Audio widget documents
    // for PipeWire nodes, which solves it with a `firstNode` accessor the
    // Bluetooth host does not have.
    property int _adapterRevision: 0

    readonly property var _adapter: {
        // Referenced so the binding re-runs on a swap; the value is unused.
        void root._adapterRevision;
        return host.adapterCount > 0 ? host.adapterAt(0) : null;
    }

    readonly property bool _powered: root._adapter ? root._adapter.powered : false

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
    available: root._adapter !== null
    onToggled: {
        if (root._adapter)
            root._adapter.setPowered(!root._powered);
    }
}
