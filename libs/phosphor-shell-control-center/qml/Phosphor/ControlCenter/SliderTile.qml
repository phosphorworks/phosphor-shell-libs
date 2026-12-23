// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Service-controlled level with separate mute, details and slider targets.

import QtQuick
import Phosphor.Design as Design

Item {
    id: root

    // An icon of Phosphor.Design.
    property string iconName: ""
    // The name of the level, for a screen reader.
    property string label: ""
    property real value: 0
    property real from: 0
    property real to: 100
    property string readout: ""
    property bool available: true
    property string detailTitle: ""
    property Component detailContent: null
    property bool detailEnabled: true
    /// The bar panel this row drills into, by the bar-widget id that opens
    /// it. Mirrors Tile.detailPanelId, and exists on BOTH because a tile
    /// and a slider are separate types: the control center reads it on
    /// whichever it is handed.
    property string detailPanelId: ""
    // The name of the details button.
    property string detailLabel: qsTr("%1 details").arg(root.label)

    readonly property bool hasDetail: root.detailEnabled && (root.detailContent !== null || root.detailPanelId !== "")
    property string controlGroup: "levels"

    signal moved(real value)
    signal detailRequested

    implicitWidth: 320
    implicitHeight: slider.implicitHeight
    opacity: root.available ? 1 : Design.Theme.disabled

    readonly property real _fraction: root.to > root.from ? Math.max(0, Math.min(1, (root.value - root.from) / (root.to - root.from))) : 0
    readonly property string _readout: {
        if (root.readout !== "")
            return root.readout;
        if (root.to <= root.from)
            return "";
        return Math.round(100 * root._fraction) + "%";
    }

    // A group for a screen reader. The slider inside is the one slider.
    Accessible.role: Accessible.Grouping
    Accessible.name: root.label

    // The slider and the details button are the Tab stops, each with its ring.
    // The arrow keys step the slider by a twentieth of the range, as the wheel
    // and the increase and decrease actions of a screen reader do.

    // How far a value from the host can be from a value that the tile sent
    // and still be its echo. The default, a two-hundredth of the range,
    // covers a host that reports whole percent of a range of 100, as the
    // audio tile does. A host with a coarser resolution adds half of its
    // resolution here. When the tolerance reaches half a step, an echo can
    // match a neighbor of its value, and the oldest match is taken.
    property real echoTolerance: Math.abs(root.to - root.from) * 0.005

    // The values that the tile sent and the host did not echo yet, oldest
    // first. A step adds to the newest. Thus a host that echoes late does not
    // stall the level, and a key after a drag starts from the drag.
    property list<real> _pending: []

    // A millionth of the range more than the tolerance, so that an echo
    // exactly at the tolerance matches also when the host stores floats.
    function _matches(a: real, b: real): bool {
        return Math.abs(a - b) <= root.echoTolerance + 1e-6 * Math.abs(root.to - root.from);
    }

    // With no value on its way, a value that matches the level of the host
    // gets no echo, because the level does not change. Thus it does not
    // wait. Each other value waits for its echo, also a value that goes
    // back to the level of the host.
    function _send(value: real): void {
        if (root._pending.length > 0 || !root._matches(value, root.value)) {
            const pending = root._pending.slice(-63);
            pending.push(value);
            root._pending = pending;
        }
        root.moved(value);
    }

    function _clamp(value: real): real {
        return Math.max(root.from, Math.min(root.to, value));
    }

    // A step starts from the newest value on its way, or else from the
    // level of the host in the range. A step that gives no new value, at an
    // end of the range, sends nothing. Thus a step up never lowers a level
    // past the end, such as a boosted volume.
    function _step(direction: int): void {
        if (!root.available)
            return;
        const span = root.to - root.from;
        const base = root._pending.length > 0 ? root._pending[root._pending.length - 1] : root._clamp(root.value);
        const next = root._clamp(base + direction * span / 20);
        if (next !== base)
            root._send(next);
    }

    // An echo removes its value and the older values. A value that the tile
    // did not send comes from the host, and the next step adds to it.
    onValueChanged: {
        const echo = root._pending.findIndex(sent => root._matches(sent, root.value));
        root._pending = echo >= 0 ? root._pending.slice(echo + 1) : [];
    }

    // The wheel starts a new sum when the tile becomes available or not.
    onAvailableChanged: wheel._sum = 0

    Design.BigSlider {
        id: slider
        objectName: "sliderTileSlider"
        // The width does not change with the details button, so the sliders of
        // a panel are in line.
        width: root.width - details.width - Design.Metrics.space4
        iconName: root.iconName
        from: root.from
        to: root.to
        value: root.value
        enabled: root.available
        Accessible.name: root.label
        Accessible.description: root._readout
        onMoved: root._send(value)
        // A screen reader can set the value through the value interface,
        // with no moved signal. Send such a value to the host. A drag sends
        // with moved, and a value equal to the clamped level of the host
        // comes from the binding. An unavailable tile sends nothing.
        onValueChanged: {
            if (slider.pressed || !root.available)
                return;
            if (!root._matches(slider.value, root._clamp(root.value)))
                root._send(slider.value);
        }
        // No stepSize: it would also round a drag to the step. The arrow keys
        // step here instead, and Right moves toward the end of the layout.
        // Increase gives a higher value in each layout direction.
        Accessible.onIncreaseAction: root._step(1)
        Accessible.onDecreaseAction: root._step(-1)
        Keys.onLeftPressed: event => {
            root._step(slider.mirrored ? 1 : -1);
            event.accepted = true;
        }
        Keys.onRightPressed: event => {
            root._step(slider.mirrored ? -1 : 1);
            event.accepted = true;
        }
        // The wheel steps once for each 120 units, a notch of a common
        // wheel. Smaller events from a touchpad or a high-resolution wheel
        // add up. A change of direction or a pause starts a new sum.
        WheelHandler {
            id: wheel

            // The longest pause in one movement, in ms. The events of one
            // movement of a wheel or a touchpad come much closer together.
            // After a longer pause, the rest of the last movement does not
            // add to the new one.
            readonly property int _gap: 400
            property real _sum: 0
            property real _last: 0

            enabled: root.available
            onWheel: event => {
                // As Slider does: the larger axis, and a natural scroll turns
                // the vertical axis.
                const x = event.angleDelta.x;
                const y = event.angleDelta.y;
                const delta = Math.abs(y) < Math.abs(x) ? x : (event.inverted ? -y : y);
                if (delta === 0)
                    return;
                const now = Date.now();
                if (wheel._sum * delta < 0 || now - wheel._last > wheel._gap)
                    wheel._sum = 0;
                wheel._last = now;
                wheel._sum += delta;
                while (Math.abs(wheel._sum) >= 120) {
                    const direction = wheel._sum > 0 ? 1 : -1;
                    wheel._sum -= direction * 120;
                    root._step(direction);
                }
            }
        }
    }
    Design.IconButton {
        id: details
        objectName: "sliderTileDetails"
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        visible: root.hasDetail
        iconName: "chevronRight"
        text: root.detailLabel
        onClicked: root.detailRequested()
    }
}
