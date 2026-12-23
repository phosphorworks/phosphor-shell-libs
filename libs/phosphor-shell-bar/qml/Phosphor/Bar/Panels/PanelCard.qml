// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// The card at the top of a page: what is true now, a value and an icon for the
// state at the other end, and the items that the page puts in it.
Rectangle {
    id: root

    property string title: ""
    property bool bigTitle: false
    // A line below the title, for a state that a value cannot tell.
    property string description: ""
    property string value: ""
    property string icon: ""
    // The state as text, for a screen reader.
    property string status: ""
    property color iconColor: Design.Theme.muted
    property alias spacing: column.spacing
    default property alias content: column.data

    width: parent ? parent.width : 0
    implicitHeight: column.implicitHeight + 2 * Design.Metrics.space12
    radius: Design.Metrics.radiusCard
    color: Design.Theme.card

    Column {
        id: column

        x: Design.Metrics.space12
        y: Design.Metrics.space12
        width: Math.max(0, parent.width - 2 * x)
        spacing: Design.Metrics.space8

        Item {
            width: parent.width
            height: heading.implicitHeight

            Column {
                id: heading

                anchors.left: parent.left
                anchors.right: state.left
                anchors.rightMargin: Design.Metrics.space8
                spacing: Design.Metrics.space2

                DetailText {
                    id: name

                    width: parent.width
                    text: root.title
                    size: root.bigTitle ? Design.Metrics.textTitle : Design.Metrics.textBody
                    font.family: root.bigTitle ? Design.Metrics.fontMono : Design.Metrics.fontUi
                    font.weight: root.bigTitle ? Design.Metrics.weightStrongMono : Design.Metrics.weightStrong
                    elide: Text.ElideMiddle
                    maximumLineCount: 1
                    wrapMode: Text.NoWrap
                }

                DetailText {
                    width: parent.width
                    visible: text !== ""
                    text: root.description
                    muted: true
                    size: Design.Metrics.textLabel
                }
            }

            Row {
                id: state

                anchors.right: parent.right
                y: (name.height - height) / 2
                spacing: Design.Metrics.space8

                DetailText {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: text !== ""
                    text: root.value
                    muted: true
                    size: Design.Metrics.textLabel
                    wrapMode: Text.NoWrap
                }

                Design.Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: root.icon !== ""
                    name: root.icon
                    color: root.iconColor
                    Accessible.role: Accessible.StaticText
                    Accessible.name: root.status
                }
            }
        }
    }
}
