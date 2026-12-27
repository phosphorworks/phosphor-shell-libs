// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.ControlCenter.NetworkTile, the Wi-Fi toggle.
//
// Owns a NetworkHost and toggles the wireless radio. The bar's Network
// widget noted that "the detailed network panel binds the same host when
// the control center tile lands" — this is that tile, and it deliberately
// owns its own host rather than sharing the bar's: NetworkHost is a thin
// view over NetworkManager's D-Bus state, and two of them cost one extra
// set of property mirrors, not two connections' worth of traffic.
//
// The toggle governs the WIRELESS RADIO specifically, not NetworkManager's
// global networking switch. Flipping the global switch from a tile labeled
// Wi-Fi would take an ethernet link down with it.

import QtQuick
import Phosphor.ControlCenter
import Phosphor.Service.Network

Tile {
    id: root

    // A test gives a host of its own.
    property var serviceHost: networkHost
    readonly property var host: root.serviceHost

    NetworkHost {
        id: networkHost
    }

    // deviceAt() is a plain function call that tracks no dependency, so the
    // binding below reads the count and this revision, as the Bluetooth tile
    // does.
    property int _deviceRevision: 0

    // A computer with only an Ethernet port has no Wi-Fi to turn on.
    readonly property bool _hasAdapter: root._adapter !== null
    readonly property var _adapter: {
        void root._deviceRevision;
        for (let i = 0; i < root.host.deviceCount; ++i) {
            const device = root.host.deviceAt(i);
            if (device && device.deviceType === NetworkDevice.Wifi && device.managed)
                return device;
        }
        return null;
    }
    // A test gives a model of its own.
    property var pointModel: accessPoints
    AccessPointModel {
        id: accessPoints
        device: root.host === networkHost ? root._adapter : null
    }
    readonly property string _networkName: {
        const path = root._adapter?.activeAccessPointPath ?? "";
        for (let i = 0; path !== "" && i < root.pointModel.count; ++i) {
            const point = root.pointModel.accessPointAt(i);
            if (point && point.dbusPath === path)
                return point.ssid;
        }
        return "";
    }

    Connections {
        target: root.host

        function onDeviceAdded(device: var): void {
            root._deviceRevision++;
        }

        function onDeviceRemoved(device: var): void {
            root._deviceRevision++;
        }
    }

    // Reachability, not the radio switch: a machine with the radio on and
    // no association is not connected. Same reading as the bar widget,
    // including UnknownConnectivity counting as online when something is
    // actually carrying traffic (distros that ship connectivity checking
    // disabled report it forever, and it is also the pre-first-check
    // value).
    readonly property bool _online: host.connectivity === NetworkHost.Full || (host.connectivity === NetworkHost.UnknownConnectivity && host.primaryConnectionType.length > 0)
    readonly property bool _limited: host.connectivity === NetworkHost.Portal || host.connectivity === NetworkHost.Limited
    readonly property bool _wireless: host.primaryConnectionType.includes("wireless")

    iconName: root.host.wirelessEnabled ? "wifi" : "wifiOff"
    label: qsTr("Wi-Fi")
    // Drills into the bar's network panel, the same surface the network
    // chip opens, instead of a second view of the same service.
    detailPanelId: "network"
    detailLabel: qsTr("Networks")
    // The name of the network that carries the traffic.
    value: root.host.wirelessEnabled && root._wireless ? root._networkName : ""
    sublabel: {
        if (!host.wirelessEnabled)
            return qsTr("Off");
        if (root._limited)
            return qsTr("Limited");
        if (root._online && root._wireless)
            return qsTr("Connected");
        // Radio on, nothing associated. Distinct from Off so the toggle's
        // state and the connection's state stay separable.
        return qsTr("Not connected");
    }
    // The radio switch, which is what this tile writes.
    active: host.wirelessEnabled
    // Networking disabled wholesale (airplane mode, or NM stopped) leaves
    // no radio to turn on, so the tile goes inert rather than offering a
    // toggle whose write NetworkManager will refuse.
    available: host.networkingEnabled && root._hasAdapter
    onToggled: {
        const enable = !root.host.wirelessEnabled;
        if (root.isHostSwitched)
            root.changeRequested(enable);
        else
            root.host.wirelessEnabled = enable;
    }
}
