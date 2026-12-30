// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design

// One picture of the wallpaper list. The current picture is on the plate of a selection, and the
// picture that the desktop has now shows the check. The list that owns the pictures has the keyboard
// focus, and `ring` shows it on the current picture.
T.AbstractButton {
    id: root
    property string path: ""
    property Component fallback: null
    property bool isCurrent: false
    property bool chosen: false
    property bool ring: false
    property int decodeWidth: 480
    readonly property real corner: isCurrent ? Design.Metrics.radiusCard : Design.Metrics.radiusControl
    // No keyboard: the list has it.
    focusPolicy: Qt.NoFocus
    hoverEnabled: true
    padding: 0
    topInset: -Design.Metrics.space4
    bottomInset: -Design.Metrics.space4
    leftInset: -Design.Metrics.space4
    rightInset: -Design.Metrics.space4
    scale: down ? Design.Metrics.pressScale : 1
    Accessible.role: Accessible.ListItem
    Accessible.name: text
    Accessible.selected: isCurrent
    Accessible.description: chosen ? qsTr("On the desktop") : ""
    Accessible.focused: ring
    Behavior on scale {
        Design.SnapSpring {
            epsilon: 0.002
        }
    }
    contentItem: Item {
        LookImage {
            anchors.fill: parent
            radius: root.corner
            path: root.path
            fallback: root.fallback
            decodeWidth: root.decodeWidth
        }
        Rectangle {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Design.Metrics.space6
            width: Design.Metrics.iconSmall + Design.Metrics.space8
            height: width
            radius: width / 2
            color: Design.Theme.surface
            visible: root.chosen
            Rectangle {
                anchors.centerIn: parent
                width: Design.Metrics.iconSmall + Design.Metrics.space4
                height: width
                radius: width / 2
                color: Design.Theme.accent
                Design.Icon {
                    anchors.centerIn: parent
                    name: "check"
                    size: Design.Metrics.iconSmall - Design.Metrics.space2
                    color: Design.Theme.ink
                }
            }
        }
    }
    background: Rectangle {
        id: plate
        radius: root.corner + Design.Metrics.space4
        color: root.isCurrent ? Design.Theme.selected : root.enabled && root.hovered ? Design.Theme.hover : "transparent"
        border.width: (root.enabled && root.hovered) || root.down ? Design.Metrics.focusWidth : 0
        border.color: Design.Theme.accent
        Item {
            id: focusState
            readonly property bool visualFocus: root.ring
        }
        Design.FocusRing {
            target: focusState
            around: plate.radius
        }
    }
}
