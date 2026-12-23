// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls.Basic as Basic
import Phosphor.Design as Design
import Phosphor.Theme

Basic.ComboBox {
    id: root
    property int labelSize: 11
    // The width of the list, for a box that shows only a picture.
    property real popupWidth: width
    implicitHeight: 30
    implicitWidth: Math.max(90, contentItem.implicitWidth + 38)
    leftPadding: 10
    rightPadding: 26
    font.family: Tokens.font_family_ui
    font.pixelSize: Math.round(labelSize * Appearance.textScale)
    font.weight: Design.Metrics.weightBody
    background: Rectangle {
        radius: 7
        color: Appearance.card
        border.width: 1
        border.color: Appearance.outline
        FocusRing {
            control: root
            controlRadius: parent.radius
        }
    }
    contentItem: Text {
        text: root.displayText
        color: Appearance.text
        font: root.font
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    indicator: Text {
        // No weight: a symbol has none.
        x: root.width - width - 9
        y: (root.height - height) / 2
        text: "⌄"
        font.pixelSize: 12
        color: Appearance.muted
    }
    delegate: Basic.ItemDelegate {
        required property int index
        required property var modelData
        width: ListView.view ? ListView.view.width : root.popupWidth
        implicitHeight: 32
        highlighted: root.highlightedIndex === index
        contentItem: Text {
            text: root.textRole ? modelData[root.textRole] : modelData
            color: Appearance.text
            font: root.font
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 5
            color: parent.highlighted ? Appearance.card : Appearance.recess
        }
    }
    popup: Basic.Popup {
        y: root.height + 4
        width: root.popupWidth
        padding: 4
        implicitHeight: Math.min(contentItem.implicitHeight + 8, 260)
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: root.popup.visible ? root.delegateModel : null
            currentIndex: root.highlightedIndex
            Basic.ScrollIndicator.vertical: Basic.ScrollIndicator {}
        }
        background: Rectangle {
            radius: 8
            color: Appearance.recess
            border.width: 1
            border.color: Appearance.outline
        }
    }
}
