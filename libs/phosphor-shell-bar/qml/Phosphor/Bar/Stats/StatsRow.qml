// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

// One resource of the computer: its icon, its name, its recent history or its
// level, and its value. A press opens its details below it.
Column {
    id: root

    required property string metric
    property bool open: false
    readonly property Item control: button
    readonly property bool alert: StatsModel.isAlert(metric)
    // Color shows a state: a resource that is too high has the danger color.
    readonly property color tint: alert ? Design.Theme.danger : Design.Theme.accent
    // A resource that fills shows its level, and the others their history.
    readonly property bool fills: metric === "memory" || metric === "storage"
    default property alias details: slot.data
    signal clicked

    width: parent ? parent.width : 0

    T.AbstractButton {
        id: button

        width: parent.width
        height: Design.Metrics.listRowHeight
        Accessible.name: StatsModel.rowLabel(root.metric) + ", " + number.text
        Accessible.description: [root.alert ? qsTr("Too high") : "", StatsModel.device(root.metric), root.open ? qsTr("The details are open.") : ""].filter(part => part !== "").join(". ")
        PlainToolTip {
            shown: button.hovered
            text: StatsModel.device(root.metric)
        }
        onClicked: root.clicked()
        // A held key presses one time.
        Keys.onReturnPressed: event => {
            if (!event.isAutoRepeat)
                clicked();
        }
        Keys.onEnterPressed: event => {
            if (!event.isAutoRepeat)
                clicked();
        }

        contentItem: Item {
            Design.Icon {
                id: glyph

                x: Design.Metrics.padRow
                anchors.verticalCenter: parent.verticalCenter
                name: StatsModel.chipIcon(root.metric)
                color: root.tint
            }

            DetailText {
                anchors.left: glyph.right
                anchors.leftMargin: Design.Metrics.space12
                anchors.verticalCenter: parent.verticalCenter
                text: StatsModel.rowLabel(root.metric)
                size: Design.Metrics.textRow
                wrapMode: Text.NoWrap
            }

            StatsChart {
                objectName: "statsTrace"
                anchors.right: number.left
                anchors.rightMargin: Design.Metrics.space12
                anchors.verticalCenter: parent.verticalCenter
                width: 64
                height: 20
                visible: !root.fills && !root.open
                metric: root.metric === "gpu" ? StatsModel.gpuMetric : root.metric
                maximum: root.metric === "network" ? Math.max(1000000, StatsModel.value("network") * 1.25) : 100
                tint: root.tint
                grid: false
            }

            Design.Meter {
                objectName: "statsLevel"
                anchors.right: number.left
                anchors.rightMargin: Design.Metrics.space12
                anchors.verticalCenter: parent.verticalCenter
                width: 64
                visible: root.fills && !root.open
                value: (root.metric === "storage" ? StatsModel.number(StatsModel.mainDrive.usage) : StatsModel.value(root.metric)) / 100
                color: root.tint
            }

            DetailText {
                id: number

                objectName: "statsValue"
                anchors.right: parent.right
                anchors.rightMargin: Design.Metrics.space10
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(72 * Appearance.textScale, implicitWidth)
                horizontalAlignment: Text.AlignRight
                text: StatsModel.rowReading(root.metric)
                size: Design.Metrics.textLabel
                font.family: Design.Metrics.fontMono
                wrapMode: Text.NoWrap
            }
        }

        background: Rectangle {
            radius: Design.Metrics.radiusControl + 2
            color: root.open ? Design.Theme.selected : button.enabled && button.hovered ? Design.Theme.hover : "transparent"

            Behavior on color {
                Design.Tint {}
            }

            Design.FocusRing {
                target: button
                around: parent.radius
            }
        }
    }

    Column {
        id: slot

        x: Design.Metrics.padRow
        width: parent.width - 2 * Design.Metrics.padRow
        height: root.open ? implicitHeight : 0
        topPadding: Design.Metrics.space8
        bottomPadding: Design.Metrics.space12
        spacing: Design.Metrics.gap
        visible: root.open
    }
}
