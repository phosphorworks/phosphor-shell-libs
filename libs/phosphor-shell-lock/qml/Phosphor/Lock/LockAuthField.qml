// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

FocusScope {
    id: root
    property var controller: null
    property Component decoration: null
    property string userName: ""
    property bool capsLock: false
    readonly property string phase: controller ? controller.phase : "idle"
    readonly property int dotCount: controller ? Array.from(controller.password).length : 0
    // An error is danger, keyboard focus the focus role. A check that runs
    // without focus is the accent: it is not keyboard focus.
    readonly property color edgeColor: phase === "error" ? Design.Theme.danger : activeFocus ? Design.Theme.focus : Design.Theme.accent
    property real _shake: 0
    property bool _jump: false
    implicitWidth: 260
    implicitHeight: Design.Metrics.fieldHeight
    activeFocusOnTab: true
    Accessible.role: Accessible.EditableText
    Accessible.name: qsTr("Password")
    Accessible.passwordEdit: true
    Accessible.description: phase === "authenticating" ? qsTr("Unlocking your session…") : controller ? controller.errorText : ""
    // A wrong password moves the field once.
    onPhaseChanged: if (phase === "error" && Appearance.motion) {
        _jump = true;
        _shake = Design.Metrics.space12;
        _jump = false;
        _shake = 0;
    }
    transform: Translate {
        x: root._shake
    }
    Behavior on _shake {
        enabled: !root._jump
        SpringAnimation {
            spring: Design.Motion.springFor(Design.Motion.snapOmega, 0.25)
            damping: Design.Motion.dampingFor(Design.Motion.snapOmega, 0.25)
            epsilon: 0.05
        }
    }
    Rectangle {
        id: plate
        objectName: "lockFieldGround"
        property bool shaderAnchor: true
        anchors.fill: parent
        radius: Design.Metrics.radiusControl + 2
        color: pointer.hovered ? Design.Theme.track : Design.Theme.field
        border.width: root.activeFocus || root.phase !== "idle" ? Design.Metrics.focusWidth : 0
        border.color: root.edgeColor

        Behavior on color {
            Design.Tint {}
        }
    }
    HoverHandler {
        id: pointer
        // The field takes no text during a check.
        enabled: root.phase !== "authenticating" && root.phase !== "dismissing"
    }
    DecorationSlot {
        anchors.fill: parent
        component: root.decoration
        contentItem: plate
        surfacePath: "shell.phosphor.lock"
    }
    // Only masked text is rendered or exposed to accessibility. The controller
    // holds one password across outputs; long passwords stay inside the field.
    Item {
        x: Design.Metrics.space12
        width: Math.max(0, marks.x - x - Design.Metrics.space8)
        height: parent.height
        clip: true
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            text: root.dotCount ? "•".repeat(Math.min(root.dotCount, 512)) : root.userName ? qsTr("Password for %1").arg(root.userName) : qsTr("Password")
            textFormat: Text.PlainText
            elide: root.dotCount ? Text.ElideNone : Text.ElideRight
            horizontalAlignment: root.dotCount && implicitWidth > width ? Text.AlignRight : Text.AlignLeft
            color: root.dotCount ? Design.Theme.text : Design.Theme.muted
            font.family: Design.Metrics.fontUi
            font.pixelSize: Math.round(Design.Metrics.textRow * Appearance.textScale)
            font.weight: Design.Metrics.weightBody
            font.letterSpacing: root.dotCount ? 2 : 0
            opacity: root.phase === "authenticating" ? 0.55 : 1
            Accessible.ignored: true
        }
        MouseArea {
            anchors.fill: parent
            onClicked: root.forceActiveFocus()
        }
    }
    Row {
        id: marks
        anchors.right: parent.right
        anchors.rightMargin: Design.Metrics.space6
        anchors.verticalCenter: parent.verticalCenter
        spacing: Design.Metrics.space4
        // Caps Lock changes what the user types, so the field shows it.
        Design.Icon {
            objectName: "lockCaps"
            anchors.verticalCenter: parent.verticalCenter
            visible: root.capsLock
            name: "capsLock"
            color: Design.Theme.warning
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("Caps Lock is on")
        }
        Item {
            width: submit.width
            height: submit.height
            Design.IconButton {
                id: submit
                objectName: "lockSubmit"
                visible: enabled
                iconName: "arrowRight"
                text: qsTr("Unlock")
                enabled: !!root.controller && root.controller.locked && root.dotCount > 0 && root.phase !== "authenticating" && root.phase !== "dismissing"
                onClicked: root.controller.submit()
            }
            Design.Spinner {
                objectName: "lockSpinner"
                anchors.centerIn: parent
                visible: root.phase === "authenticating"
            }
            Design.Icon {
                anchors.centerIn: parent
                visible: root.phase === "dismissing"
                name: "check"
                color: Design.Theme.success
            }
        }
    }
}
