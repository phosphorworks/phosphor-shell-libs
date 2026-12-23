// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// One value with its name.
Item {
    property string label: ""
    property string value: ""

    width: parent ? parent.width : 0
    implicitHeight: Design.Metrics.lineBody
    Accessible.role: Accessible.StaticText
    Accessible.name: label + ", " + value

    DetailText {
        anchors.left: parent.left
        anchors.right: amount.left
        anchors.rightMargin: Design.Metrics.space8
        anchors.verticalCenter: parent.verticalCenter
        text: parent.label
        muted: true
        size: Design.Metrics.textLabel
        wrapMode: Text.NoWrap
        elide: Text.ElideRight
        Accessible.ignored: true
    }

    DetailText {
        id: amount

        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        text: parent.value
        size: Design.Metrics.textLabel
        font.family: Design.Metrics.fontMono
        Accessible.ignored: true
    }
}
