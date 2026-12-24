// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.ControlCenter.AudioTile, the default-sink volume slider.
//
// Binds to the process-global PipeWireHost singleton and drives the
// default sink's linear amplitude. The details button opens the sound page,
// which has the mute button and the devices.
//
// PipeWire echoes a volume write back through propsChanged. SliderTile keeps
// the level of the user until then, and after it the handle follows what the
// server actually applied.

import QtQuick
import Phosphor.ControlCenter
import Phosphor.Service.PipeWire

SliderTile {
    id: root

    // The sink whose volume this tile drives: the default sink when
    // PipeWire publishes one, otherwise the first sink present. The
    // fallback matters because `default.audio.sink` comes from the
    // metadata module, and a session without it (or before it publishes)
    // would otherwise leave the tile inert on a box with working sinks.
    //
    // `sinks.firstNode`, not `sinks.nodeAt(0)`: the latter is a plain
    // function call that tracks no dependency, and pairing it with `count`
    // does not fix that. A PipeWire restart landing on the same number of
    // sinks replaces every node without moving the count, so a count-gated
    // binding would drive a node owned by the destroyed connection for the
    // rest of the session. Same reasoning as the bar's Audio widget.
    readonly property PwNode node: PipeWireHost.defaultSink ? PipeWireHost.defaultSink : sinks.firstNode

    Connections {
        target: root.node
        function onWriteFailed(): void {
            root.refuse();
        }
    }
    // The daemon reports a refusal as an error of the connection.
    Connections {
        target: PipeWireHost
        function onError(): void {
            root.refuse();
        }
    }

    PwSinkModel {
        id: sinks

        connection: PipeWireHost.connection
    }

    iconName: (root.node?.muted ?? false) || root.value === 0 ? "volumeMute" : root.value < 50 ? "volumeLow" : "volume"
    label: qsTr("Volume")
    // Drills into the bar's audio panel, the same surface the audio
    // chip opens, instead of a second view of the same service.
    detailPanelId: "audio"
    detailLabel: qsTr("Sound")
    // The sound page has the mute button and the devices.
    readout: root.node?.muted ? qsTr("Muted") : ""
    from: 0
    to: 100
    subject: root.node
    value: Math.round((root.node?.volumeLevel ?? 0) * 100)
    // Gate on a RESOLVED sink, not merely a live PipeWire connection: with
    // no sink there is nothing to drive, and a slider sitting at zero would
    // be a false readout rather than an absent one.
    available: root.node !== null
    onMoved: v => {
        if (!root.node)
            return;
        // PwNode takes a boost above 1, so the UI owns the clamp.
        root.node.setVolumeLevel(Math.max(0, Math.min(1, v / 100)));
    }
}
