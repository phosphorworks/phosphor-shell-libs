// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Widgets

// A switch that shows the state of a service. A click asks the service, and
// the switch moves when the service reports the new state in `on`.
T.AbstractButton {
    id: root
    Keys.forwardTo: Design.HeldKeys
    property bool on: false
    // More about the service, for the tooltip and a screen reader.
    property string note: ""
    implicitWidth: 44
    implicitHeight: 26
    Accessible.role: Accessible.CheckBox
    Accessible.checkable: true
    Accessible.description: note
    PlainToolTip {
        shown: root.hovered
        text: root.note
    }
    Accessible.checked: on
    opacity: Design.Theme.disabledOpacity(root)
    background: Rectangle {
        radius: height / 2
        color: root.on ? Design.Theme.accent : Design.Theme.track
        Behavior on color {
            Design.Tint {}
        }
        Design.FocusRing {
            target: root
            around: parent.radius
        }
        Rectangle {
            objectName: "detailSwitchHover"
            anchors.fill: parent
            radius: parent.radius
            color: root.enabled && root.hovered ? Design.Theme.hover : "transparent"
            Behavior on color {
                Design.Tint {}
            }
        }
        Rectangle {
            x: (root.on !== root.mirrored) ? parent.width - width - 3 : 3
            y: 3
            width: root.down ? 27 : 20
            height: 20
            radius: height / 2
            color: root.on ? Design.Theme.ink : Design.Theme.muted
            Behavior on x {
                Design.SnapSpring {}
            }
            Behavior on width {
                Design.SnapSpring {}
            }
        }
    }
}
