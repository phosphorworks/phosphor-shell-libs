// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Theme

Column {
    id: root
    property bool detailed: false
    width: parent ? parent.width : 0
    spacing: detailed ? 12 : 13
    Repeater {
        model: root.detailed ? StatsModel.drives.length : Math.min(2, StatsModel.drives.length)
        Rectangle {
            id: drive
            required property int index
            readonly property var driveData: index < StatsModel.drives.length ? StatsModel.drives[index] : ({})
            readonly property bool low: StatsModel.isUsageAlert(StatsModel.number(driveData.usage))
            readonly property real paddingSize: root.detailed ? 16 : 0
            width: root.width
            height: content.implicitHeight + paddingSize * 2
            radius: Appearance.radius * 0.6
            color: root.detailed ? Qt.alpha(Appearance.card, 0.4) : "transparent"
            border.width: root.detailed ? 1 : 0
            border.color: low ? Qt.alpha(Design.Theme.danger, 0.72) : Appearance.outline
            Column {
                id: content
                x: drive.paddingSize
                y: drive.paddingSize
                width: parent.width - drive.paddingSize * 2
                spacing: 8
                RowLayout {
                    width: parent.width
                    spacing: 8
                    DetailText {
                        Layout.fillWidth: true
                        text: drive.driveData.mount === "/" ? qsTr("System") : drive.driveData.mount === "/home" ? qsTr("Home") : drive.driveData.name || drive.driveData.mount || ""
                        size: root.detailed ? 12 : 10
                        elide: Text.ElideMiddle
                        wrapMode: Text.NoWrap
                    }
                    DetailText {
                        text: drive.low ? qsTr("%1 free · Low space").arg(StatsModel.bytes(drive.driveData.free)) : qsTr("%1 free").arg(StatsModel.bytes(drive.driveData.free))
                        color: drive.low ? Design.Theme.danger : Appearance.muted
                        size: 9
                    }
                }
                DetailText {
                    visible: root.detailed
                    width: parent.width
                    text: (drive.driveData.mount || "") + " · " + (drive.driveData.device || "")
                    muted: true
                    size: 9
                    elide: Text.ElideMiddle
                    wrapMode: Text.NoWrap
                }
                Rectangle {
                    width: parent.width
                    height: 5
                    radius: 2
                    color: Qt.tint(Appearance.recess, Qt.alpha(Appearance.muted, 0.15))
                    Rectangle {
                        width: parent.width * Math.max(0, Math.min(1, (drive.driveData.usage ?? 0) / 100))
                        height: parent.height
                        radius: 2
                        color: drive.low ? Design.Theme.danger : Appearance.stops[3]
                    }
                }
                RowLayout {
                    visible: root.detailed
                    width: parent.width
                    DetailText {
                        Layout.fillWidth: true
                        text: qsTr("%1 / %2").arg(StatsModel.bytes(drive.driveData.used)).arg(StatsModel.bytes(drive.driveData.total))
                        muted: true
                        size: 9
                    }
                    DetailText {
                        text: qsTr("%1 used").arg(StatsModel.percent(drive.driveData.usage))
                        muted: true
                        size: 9
                    }
                }
            }
        }
    }
    DetailText {
        visible: StatsModel.drives.length === 0
        width: parent.width
        text: qsTr("No local drive readings available.")
        muted: true
        size: 11
    }
}
