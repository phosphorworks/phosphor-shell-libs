// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.Bar.Bluetooth, an adapter power state indicator.
//
// Self-contained: owns a BluetoothHost. Bluetooth is on when one adapter
// is on, as in the tile of the control center. Hides entirely when the machine has no Bluetooth adapter.
// Paired-device detail and connect/disconnect live in BluetoothPanel,
// which the chip's `activated` opens and which binds its own host.

import QtQuick
import Phosphor.Theme
import Phosphor.Widgets
import Phosphor.Service.Bluetooth

BarWidget {
    id: root

    /// Relayed by BarController as BarRegistry.widgetActivated("bluetooth").
    /// See Network.qml for why this is declared per widget rather than on
    /// BarWidget.
    signal activated

    BluetoothHost {
        id: host
    }

    readonly property bool powered: {
        for (let i = 0; i < host.adapterCount; ++i) {
            if (host.adapterAt(i)?.powered)
                return true;
        }
        return false;
    }

    // No adapter means no Bluetooth hardware: hide rather than show a
    // perpetually-off glyph.
    // Named rather than repeated: this value feeds the collapse
    // arithmetic as well as the glyph, so a bare literal in both places
    // could silently desync them. Matches Tray's local convention.
    readonly property int iconSize: 18

    available: host.adapterCount > 0
    contentWidth: root.iconSize
    contentHeight: root.iconSize

    Accessible.role: Accessible.Indicator
    Accessible.name: root.powered ? qsTr("Bluetooth on") : qsTr("Bluetooth off")

    ShellIcon {
        anchors.centerIn: parent
        width: root.iconSize
        height: root.iconSize
        // Standard icon themes use network-bluetooth-* names rather than bare
        // bluetooth-* names, so both states resolve to a real glyph.
        source: root.powered ? "network-bluetooth-activated" : "network-bluetooth"
        isMask: true
        color: root.powered ? Theme.primary : Appearance.muted
        scale: trigger.pressed ? 0.94 : 1
        opacity: trigger.lit ? 1 : 0.85

        Behavior on scale {
            NumberAnimation {
                duration: Motion.duration_tick
                easing: Motion.reveal
            }
        }
        Behavior on opacity {
            NumberAnimation {
                duration: trigger.lit ? Motion.duration_enter : Motion.duration_release
                easing: trigger.lit ? Motion.enter : Motion.release
            }
        }
    }

    ChipTrigger {
        id: trigger

        actionName: qsTr("Show Bluetooth panel")
        // An adapter is what the panel acts on: powering the radio, listing
        // devices, starting discovery all go through one. With none there is
        // nothing to show, and the chip is hidden anyway.
        active: host.adapterCount > 0
        onTriggered: root.activated()
    }
}
