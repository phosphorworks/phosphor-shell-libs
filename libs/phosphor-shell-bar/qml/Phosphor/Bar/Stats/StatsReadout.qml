// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// The readings of the bar in one of three styles. `numbers` has the icon and the
// value of each reading. `meters` has one small meter for each reading, and
// `traces` the recent history of each one. The names are in the tooltip of the
// chip. A reading that is too high has the danger color.
Row {
    id: root

    property var metrics: StatsModel.metrics
    property string style: StatsModel.style
    property color ink: Design.Theme.text
    property var reading: metric => StatsModel.reading(metric)

    // From 0 to 1. A network has no upper limit when the link gives no speed.
    function level(metric: string): real {
        const value = StatsModel.value(metric);
        if (value < 0)
            return 0;
        if (metric === "network") {
            const speed = StatsModel.number(StatsModel.network.speed);
            return speed > 0 ? Math.min(1, value * 8 / (speed * 1000000)) : 0;
        }
        return Math.min(1, value / 100);
    }

    TextMetrics {
        id: twoDigits

        text: "00%"
        font.family: Design.Metrics.fontUi
        font.pixelSize: Design.Metrics.textBody
        font.weight: Design.Metrics.weightStrong
        font.features: {
            "tnum": 1
        }
    }

    spacing: style === "meters" ? Design.Metrics.space2 + 1 : Design.Metrics.space8

    Repeater {
        model: root.metrics

        Item {
            id: cell

            required property string modelData
            readonly property bool alert: StatsModel.isAlert(modelData)
            readonly property color tint: alert ? Design.Theme.danger : root.ink

            objectName: "stat-" + modelData
            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            implicitWidth: root.style === "numbers" ? numbers.implicitWidth : root.style === "meters" ? 4 : 40
            implicitHeight: Design.Metrics.iconSize

            Row {
                id: numbers

                anchors.verticalCenter: parent.verticalCenter
                visible: root.style === "numbers"
                spacing: Design.Metrics.iconGap

                Design.Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: StatsModel.chipIcon(cell.modelData)
                    color: cell.tint
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    // A percentage keeps the width of two digits, so the widgets
                    // of the bar do not move when it goes from 9 to 10.
                    width: text.endsWith("%") || text === "—" ? Math.max(implicitWidth, Math.ceil(twoDigits.advanceWidth)) : implicitWidth
                    text: root.reading(cell.modelData)
                    textFormat: Text.PlainText
                    color: cell.tint
                    font.family: Design.Metrics.fontUi
                    font.pixelSize: Design.Metrics.textBody
                    font.weight: Design.Metrics.weightStrong
                    font.features: {
                        "tnum": 1
                    }
                }
            }

            Rectangle {
                anchors.centerIn: parent
                visible: root.style === "meters"
                width: 4
                height: 16
                radius: 2
                color: Design.Theme.track

                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: Math.max(2, parent.height * root.level(cell.modelData))
                    radius: 2
                    color: cell.alert ? Design.Theme.danger : Design.Theme.accent

                    Behavior on height {
                        Design.TrailSpring {}
                    }
                }
            }

            StatsChart {
                anchors.centerIn: parent
                visible: root.style === "traces"
                width: 40
                height: 16
                metric: cell.modelData === "gpu" ? StatsModel.gpuMetric : cell.modelData
                maximum: cell.modelData === "memory" ? Math.max(1, StatsModel.number(StatsModel.memory.total)) : cell.modelData === "network" ? Math.max(1000000, StatsModel.value("network") * 1.25) : 100
                tint: cell.alert ? Design.Theme.danger : Design.Theme.accent
                grid: false
            }
        }
    }
}
