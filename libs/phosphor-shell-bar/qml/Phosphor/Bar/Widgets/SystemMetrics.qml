// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Shell

// The load of the system. The tooltip has the name and the value of each
// reading that the user chose.
Design.BarChip {
    id: root

    property bool expanded: false
    readonly property string readings: StatsModel.metrics.map(metric => StatsModel.label(metric) + " " + (metric === "network" ? StatsModel.rate(StatsModel.network.down) : StatsModel.reading(metric))).join(", ")

    signal activated

    text: qsTr("System numbers. %1").arg(readings)
    active: expanded
    onClicked: activated()
    onVisibleChanged: SystemStats.watch(root, visible)
    Component.onCompleted: SystemStats.watch(root, visible)
    Component.onDestruction: SystemStats.watch(root, false)

    StatsReadout {
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        ink: root.ink
    }

    BarTip {
        parent: root
        shown: root.hovered && !root.active
        text: root.readings
    }
}
