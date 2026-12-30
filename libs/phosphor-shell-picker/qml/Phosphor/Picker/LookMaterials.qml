// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design

// The three materials of the surfaces, each a card with a short text.
Row {
    id: root
    property string current: ""
    // Each option is { value, text, description }, and `enabled` is false for one that cannot apply.
    property var options: []
    signal chosen(string value)
    spacing: Design.Metrics.gap
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Material")

    Repeater {
        // The number, so that a change of an option does not make the cards again and drop the focus.
        model: root.options.length
        T.AbstractButton {
            id: card
            Keys.forwardTo: Design.HeldKeys
            required property int index
            readonly property var modelData: root.options[index]
            readonly property bool on: modelData.value === root.current
            objectName: "material-" + modelData.value
            width: (root.width - (root.options.length - 1) * root.spacing) / root.options.length
            height: Math.max(68, texts.implicitHeight + 2 * Design.Metrics.space12)
            enabled: modelData.enabled ?? true
            opacity: enabled ? 1 : Design.Theme.disabled
            hoverEnabled: true
            Accessible.role: Accessible.RadioButton
            Accessible.checkable: true
            Accessible.checked: on
            Accessible.name: modelData.text
            Accessible.description: modelData.description
            onClicked: root.chosen(modelData.value)
            background: Rectangle {
                radius: Design.Metrics.radiusControl
                color: card.on ? Design.Theme.selected : card.enabled && card.hovered ? Design.Theme.hover : Design.Theme.field
                border.width: card.on ? Design.Metrics.focusWidth : Design.Metrics.lineWidth
                border.color: card.on ? Design.Theme.accent : Design.Theme.line
                Design.FocusRing {
                    target: card
                    around: parent.radius
                }
            }
            contentItem: Item {
                Column {
                    id: texts
                    x: Design.Metrics.space12
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 2 * Design.Metrics.space12
                    spacing: Design.Metrics.space2
                    LookText {
                        width: parent.width
                        text: card.modelData.text
                        strong: true
                    }
                    LookText {
                        width: parent.width
                        text: card.modelData.description
                        size: Design.Metrics.textCaption
                        muted: true
                    }
                }
            }
        }
    }
}
