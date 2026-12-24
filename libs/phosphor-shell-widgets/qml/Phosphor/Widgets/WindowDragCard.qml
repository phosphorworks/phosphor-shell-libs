// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// The window that the user drags: its icon and its name, for the place below the pointer.
Rectangle {
    id: root

    property string text: ""
    property string iconSource: ""
    // The room for the card. A longer name ends with three dots.
    property real room: 240

    implicitWidth: Math.min(room, row.implicitWidth + 2 * Design.Metrics.gapLoose)
    implicitHeight: row.implicitHeight + 2 * Design.Metrics.gap
    radius: Design.Metrics.radiusControl
    color: Design.Theme.surface
    border.width: Design.Metrics.lineWidth
    border.color: Design.Theme.accent
    Accessible.ignored: true

    Row {
        id: row

        anchors.centerIn: parent
        spacing: Design.Metrics.space6

        AppIcon {
            id: icon

            anchors.verticalCenter: parent.verticalCenter
            width: Design.Metrics.iconSmall
            height: width
            source: root.iconSource
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, Math.min(implicitWidth, root.room - 2 * Design.Metrics.gapLoose - icon.width - row.spacing))
            text: root.text
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: Design.Theme.text
            font.family: Design.Metrics.fontUi
            font.pixelSize: Design.Metrics.textCaption
            font.weight: Design.Metrics.weightStrong
        }
    }
}
