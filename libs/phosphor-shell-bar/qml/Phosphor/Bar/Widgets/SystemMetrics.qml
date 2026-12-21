// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls.Basic
import Phosphor.Theme
import Phosphor.Shell
import Phosphor.Widgets as Widgets

AbstractButton {
    id: root
    property real railT: 0.8
    property bool expanded: false
    signal activated
    implicitWidth: readings.implicitWidth + 10
    implicitHeight: 34
    leftPadding: 5
    rightPadding: 5
    Accessible.name: qsTr("System stats. %1").arg(StatsModel.metrics.map(metric => StatsModel.label(metric) + " " + (metric === "network" ? StatsModel.rate(StatsModel.network.down) : StatsModel.reading(metric))).join(", "))
    onClicked: activated()
    onVisibleChanged: SystemStats.watch(root, visible)
    Component.onCompleted: SystemStats.watch(root, visible)
    Component.onDestruction: SystemStats.watch(root, false)
    background: Rectangle {
        radius: 8
        color: root.expanded ? Qt.tint(Appearance.card, Qt.alpha(Appearance.stops[1], 0.1)) : root.hovered ? Appearance.card : Qt.alpha(Appearance.recess, 0.22)
        border.width: root.expanded ? 1 : 0
        border.color: Appearance.outline
        Widgets.FocusRing {
            control: root
            controlRadius: parent.radius
        }
    }
    contentItem: Item {
        StatsReadout {
            id: readings
            cellWidth: 37
            spacing: 5
            anchors.centerIn: parent
        }
    }
    ToolTip.visible: hovered
    ToolTip.delay: 800
    ToolTip.text: qsTr("System stats")
}
