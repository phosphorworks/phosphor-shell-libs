// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// The choice of the placement mode of a map. With placement off, no mode is on.
Design.Segmented {
    id: root

    // Duck-typed: a PlacementMapScreen.
    property var map: null
    readonly property var current: map ? map.mode : -1

    label: qsTr("Placement")
    options: [
        {
            "value": 0,
            "text": qsTr("Snapping")
        },
        {
            "value": 1,
            "text": qsTr("Tiling")
        },
        {
            "value": 2,
            "text": qsTr("Scrolling")
        }
    ]
    value: current
    Accessible.description: options.find(option => option.value === current)?.text ?? qsTr("Placement off")
    onPicked: next => {
        // The press replaced the binding, and the placement service can refuse the change.
        value = Qt.binding(() => root.current);
        map?.setPlacementMode(next);
    }
}
