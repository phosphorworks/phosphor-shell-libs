// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Shell

// The workspaces, one dot for each. The tooltip and the accessible name of a dot
// have the number, the name that the user gave and the layout mode.
Item {
    id: root

    property string screenName: ""
    property real maximumWidth: 10000
    readonly property real minimumWidth: facts.count > 0 ? Design.Metrics.targetMin : 0
    // All the dots.
    readonly property real neededWidth: facts.count * Design.Metrics.targetMin
    // With no room for all of them, the strip shows the workspaces around the
    // current one. The wheel, the map pane and the overview reach the others.
    readonly property int shownCount: Math.max(1, Math.min(facts.count, Math.floor(maximumWidth / Design.Metrics.targetMin)))
    readonly property int firstShown: Math.max(0, Math.min(facts.count - shownCount, facts.current - Math.floor(shownCount / 2)))
    property WorkspaceFacts facts: WorkspaceFacts {
        screenName: root.screenName
    }

    signal picked(int index)

    onPicked: index => {
        const entry = facts.entries[index];
        if (entry && !entry.active)
            Workspaces.switchTo(entry.id);
    }

    implicitWidth: facts.count > 0 ? strip.implicitWidth : 0
    implicitHeight: strip.implicitHeight

    Design.WorkspaceStrip {
        id: strip

        objectName: "workspaceStrip"
        anchors.centerIn: parent
        count: root.facts.count > 0 ? root.shownCount : 0
        first: root.firstShown
        current: root.facts.current
        occupied: root.facts.occupied
        urgent: root.facts.urgent
        labels: root.facts.labels
        onPicked: index => root.picked(index)
        onHoveredItemChanged: {
            if (hoveredItem)
                root._tipDot = hoveredItem;
        }
    }

    // The last dot below the pointer: the tooltip keeps it while it fades.
    property Item _tipDot: null

    BarTip {
        objectName: "workspaceTip"
        parent: root._tipDot ?? strip
        shown: strip.hovered >= 0
        text: root._tipDot ? root._tipDot.Accessible.name : ""
    }

    WheelHandler {
        // A touchpad sends small steps. One workspace is one notch of a wheel.
        property real travel: 0

        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: event => {
            travel += event.angleDelta.y;
            if (Math.abs(travel) < 120)
                return;
            const next = root.facts.current + (travel > 0 ? -1 : 1);
            travel = 0;
            if (next >= 0 && next < root.facts.count)
                root.picked(next);
        }
    }
}
