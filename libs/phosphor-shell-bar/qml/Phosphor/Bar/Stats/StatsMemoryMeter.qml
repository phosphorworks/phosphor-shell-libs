// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Theme

Row {
    id: root
    property real used: StatsModel.number(StatsModel.memory.used)
    property real cached: StatsModel.number(StatsModel.memory.cached)
    property real free: StatsModel.number(StatsModel.memory.free)
    property real total: Math.max(1, StatsModel.number(StatsModel.memory.total))
    property color tint: Appearance.stops[1]
    height: 7
    spacing: 3
    Accessible.ignored: true
    Repeater {
        model: 3
        Rectangle {
            required property int index
            readonly property real segmentValue: index === 0 ? root.used : index === 1 ? root.cached : root.free
            width: Math.max(0, root.width - root.spacing * 2) * Math.max(0, Math.min(1, segmentValue / root.total))
            height: root.height
            radius: 1
            color: index === 0 ? root.tint : index === 1 ? Qt.tint(Appearance.card, Qt.alpha(root.tint, 0.35)) : Qt.tint(Appearance.recess, Qt.alpha(Appearance.muted, 0.15))
        }
    }
}
