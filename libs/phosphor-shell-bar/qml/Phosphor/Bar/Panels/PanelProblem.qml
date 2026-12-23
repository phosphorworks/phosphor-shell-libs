// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// A problem of one item: what is true, and the one action that solves it. No
// text shows nothing.
Item {
    id: root

    property string text: ""
    property string action: ""
    signal activated

    width: parent ? parent.width : 0
    implicitHeight: Math.max(label.implicitHeight, fix.visible ? fix.implicitHeight : 0)
    visible: text !== ""

    onTextChanged: if (text)
        Accessible.announce(text, Accessible.Polite)

    DetailText {
        id: label

        anchors.verticalCenter: parent.verticalCenter
        width: parent.width - (fix.visible ? fix.width + Design.Metrics.space12 : 0)
        text: root.text
        muted: true
        size: Design.Metrics.textLabel
    }

    Design.PushButton {
        id: fix

        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        visible: root.action !== ""
        text: root.action
        onClicked: root.activated()
    }
}
