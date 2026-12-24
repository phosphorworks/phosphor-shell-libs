// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Service-controlled level with separate mute, details and slider targets.

import QtQuick
import Phosphor.Design as Design
import Phosphor.Widgets

Item {
    id: root

    // An icon of Phosphor.Design.
    property string iconName: ""
    // The name of the level, for a screen reader.
    property string label: ""
    property real value: 0
    // The device that has the level. A new one ends a drag.
    property var subject: null
    // The longest time in ms that the device needs to answer. See SliderLink.
    property alias patience: link.patience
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

    // The device refused a level, so the slider shows the level of the device at once.
    function refuse(): void {
        link.refuse();
    }

    function _step(direction: int): void {
        link.step(direction * (root.to - root.from) / 20);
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
        enabled: root.available
        Accessible.name: root.label
        // While the device is late, this is the level that the slider shows.
        Accessible.description: root.readout !== "" || root.to <= root.from ? root._readout : Math.round(100 * slider.position) + "%"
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
        // A step starts from the newest value that the user asked for. Thus a
        // host that echoes late does not stall the level.
        SliderLink {
            id: link

            slider: slider
            host: root.value
            subject: root.subject
            tolerance: root.echoTolerance
            onAsked: value => root.moved(value)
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
