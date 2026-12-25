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
    // Why the placement service refused the last choice. The owner shows it near the choice.
    readonly property string refusal: refusalText(map?.modeFault ?? "", map?.refusedMode ?? -1)

    function refusalText(fault: string, mode: int): string {
        const name = options.find(option => option.value === mode)?.text ?? qsTr("Placement");
        switch (fault) {
        case "":
            return "";
        case "mode_off":
            return qsTr("%1 is off in the settings").arg(name);
        case "screen_off":
            return qsTr("%1 is off for this screen").arg(name);
        case "activity_off":
            return qsTr("%1 is off for this activity").arg(name);
        case "mode_rule":
            return qsTr("A rule sets the mode");
        case "no_layout":
            return qsTr("No layout for this mode");
        default:
            return qsTr("Could not save the mode");
        }
    }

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
