// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design

// A choice from the colors of the palette. The chosen color is a rounded square with a ring.
Row {
    id: root
    property string label: ""
    // Each option is { value, name, color }, and `text` is a short label on the color.
    property var options: []
    property var current
    signal chosen(var value)
    // The focus ring stands outside the ring of the selection. This gap keeps two neighbors apart.
    spacing: Design.Metrics.space16
    Accessible.role: Accessible.Grouping
    Accessible.name: label

    Repeater {
        // The number, so that a new color does not make the buttons again and drop the focus.
        model: root.options.length
        T.AbstractButton {
            id: swatch
            Keys.forwardTo: Design.HeldKeys
            required property int index
            readonly property var modelData: root.options[index]
            readonly property bool on: modelData.value === root.current
            objectName: "swatch-" + modelData.value
            width: mark.visible ? mark.implicitWidth + 2 * Design.Metrics.space10 : 26
            height: 26
            scale: down ? Design.Metrics.pressScaleSmall : 1
            Accessible.role: Accessible.RadioButton
            Accessible.checkable: true
            Accessible.checked: on
            Accessible.name: modelData.name
            onClicked: root.chosen(modelData.value)
            Behavior on scale {
                Design.SnapSpring {
                    epsilon: 0.002
                }
            }
            background: Rectangle {
                id: face
                radius: swatch.on ? 8 : 13
                color: swatch.modelData.color
                Behavior on radius {
                    Design.SnapSpring {}
                }
                Rectangle {
                    anchors.fill: parent
                    radius: parent.radius
                    color: swatch.enabled && swatch.hovered ? Design.Theme.hover : "transparent"
                    Behavior on color {
                        Design.Tint {}
                    }
                }
                Rectangle {
                    id: ring
                    anchors.fill: parent
                    anchors.margins: -Design.Metrics.focusOffset
                    radius: face.radius + Design.Metrics.focusOffset
                    color: "transparent"
                    border.width: swatch.on ? Design.Metrics.focusWidth : 0
                    border.color: Design.Theme.text
                    Design.FocusRing {
                        target: swatch
                        around: ring.radius
                    }
                }
            }
            contentItem: Item {
                LookText {
                    id: mark
                    anchors.centerIn: parent
                    visible: mark.text !== ""
                    text: swatch.modelData.text ?? ""
                    size: Design.Metrics.textCaption
                    strong: true
                    wrapMode: Text.NoWrap
                    color: swatch.modelData.ink ?? Design.Theme.text
                }
            }
        }
    }
}
