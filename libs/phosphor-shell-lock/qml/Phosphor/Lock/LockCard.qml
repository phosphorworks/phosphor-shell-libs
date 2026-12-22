// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme

// The account and its password: the avatar, the field, and the reason of the
// last failure below them.
FocusScope {
    id: root
    property var controller: null
    property Component decoration: null
    property string userName: ""
    property var keyboard: null
    readonly property string phase: controller ? controller.phase : "idle"
    implicitWidth: Design.Metrics.fieldHeight + Design.Metrics.gap + 260
    implicitHeight: field.height + message.height
    function focusPassword() {
        field.forceActiveFocus();
    }
    Design.Avatar {
        id: avatar
        width: Design.Metrics.fieldHeight
        height: width
        size: width
        name: root.userName
        icon: root.userName === "" ? "user" : ""
    }
    LockAuthField {
        id: field
        objectName: "lockPassword"
        anchors.left: avatar.right
        anchors.leftMargin: Design.Metrics.gap
        anchors.right: parent.right
        controller: root.controller
        decoration: root.decoration
        userName: root.userName
        capsLock: !!root.keyboard && root.keyboard.capsLock
        focus: true
    }
    // The line keeps its height, so nothing moves when a reason shows.
    Text {
        id: message
        objectName: "lockMessage"
        anchors.top: field.bottom
        anchors.left: field.left
        anchors.right: parent.right
        height: Math.max(implicitHeight, 2 * Design.Metrics.lineBody + topPadding)
        topPadding: Design.Metrics.space8
        text: root.phase === "error" ? root.controller.errorText : ""
        textFormat: Text.PlainText
        color: Design.Theme.danger
        font.family: Design.Metrics.fontUi
        font.pixelSize: Math.round(Design.Metrics.textLabel * Appearance.textScale)
        font.weight: Design.Metrics.weightBody
        wrapMode: Text.WordWrap
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
