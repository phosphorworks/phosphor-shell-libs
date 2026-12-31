// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design

// The picture at the pointer while the user drags icons: a stack of not more than three files.
Item {
    id: root

    property int count: 1
    readonly property int _shown: Math.max(1, Math.min(3, count))

    implicitWidth: Metrics.space32 + Metrics.space6 * (_shown - 1)
    implicitHeight: implicitWidth

    Repeater {
        model: root._shown

        Rectangle {
            required property int index

            x: Metrics.space6 * index
            y: Metrics.space6 * index
            width: Metrics.space32
            height: width
            radius: Metrics.radiusInner
            color: Theme.surface
            border.width: Metrics.lineWidth
            border.color: Theme.line

            Icon {
                anchors.centerIn: parent
                name: "file"
                size: Metrics.iconSmall
                color: Theme.muted
            }
        }
    }
}
