// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import Phosphor.Theme
import Phosphor.Shell

Row {
    id: root

    property real maximumWidth: 10000
    readonly property int count: Workspaces.count
    readonly property int current: Workspaces.activeIndex - 1
    readonly property real _step: 24 + spacing
    readonly property real minimumWidth: count > 0 ? 24 : 0
    // With no room for all of them, the row shows the workspaces around the
    // current one. The map pane and the overview have all of them.
    readonly property int shownCount: Math.max(1, Math.min(count, Math.floor((maximumWidth + spacing) / _step)))
    readonly property int firstShown: Math.max(0, Math.min(count - shownCount, current - Math.floor(shownCount / 2)))

    spacing: 4

    Repeater {
        model: Workspaces.model
        AbstractButton {
            required property string workspaceId
            required property string name
            required property bool isActive
            required property int index
            visible: index >= root.firstShown && index < root.firstShown + root.shownCount
            width: 24
            height: 25
            Accessible.name: qsTr("Switch to %1").arg(name)
            onClicked: Workspaces.switchTo(workspaceId)
            contentItem: Text {
                text: String(parent.index + 1).padStart(2, "0")
                color: parent.isActive ? Appearance.text : Appearance.muted
                font.family: Tokens.font_family_mono
                font.pixelSize: Math.round((10) * Appearance.textScale)
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            background: Rectangle {
                radius: 5
                color: parent.isActive ? Appearance.card : "transparent"
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 2
                    radius: 1
                    color: Appearance.stops[1]
                    visible: parent.parent.isActive
                }
            }
        }
    }
}
