// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design

// A tooltip that draws its text as it is. The attached ToolTip of Qt reads
// markup in the text, and the name of a network, of a device or of a window
// comes from outside. `shown` is the condition, for example `hovered`.
//
//   PlainToolTip { shown: button.hovered; text: network.ssid }
T.ToolTip {
    id: root

    property bool shown: false

    x: parent ? (parent.width - implicitWidth) / 2 : 0
    y: -implicitHeight - Design.Metrics.space6
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    margins: Design.Metrics.space6
    padding: Design.Metrics.space6
    horizontalPadding: Design.Metrics.space10
    delay: 700
    visible: shown && text !== ""
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent | T.Popup.CloseOnReleaseOutsideParent

    contentItem: Text {
        text: root.text
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: Design.Theme.text
        font.family: Design.Metrics.fontUi
        font.pixelSize: Design.Metrics.textLabel
        font.weight: Design.Metrics.weightBody
    }
    background: Rectangle {
        radius: Design.Metrics.radiusControl - 2
        color: Design.Theme.track
    }
}
