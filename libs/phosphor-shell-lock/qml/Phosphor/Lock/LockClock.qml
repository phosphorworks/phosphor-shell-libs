// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme

Column {
    id: root
    property date now: new Date()
    property bool centered: false
    property int timeSize: Design.Metrics.textDisplay
    spacing: Design.Metrics.space8
    Text {
        width: parent.width
        horizontalAlignment: root.centered ? Text.AlignHCenter : Text.AlignLeft
        text: Qt.formatTime(root.now, "HH:mm")
        color: Design.Theme.text
        font.family: Design.Metrics.fontUi
        font.features: {
            "tnum": 1
        }
        font.pixelSize: root.timeSize
        font.weight: Design.Metrics.weightBody
    }
    Text {
        width: parent.width
        horizontalAlignment: root.centered ? Text.AlignHCenter : Text.AlignLeft
        text: root.now.toLocaleDateString(Qt.locale(), "dddd, d MMMM")
        color: Design.Theme.muted
        font.family: Design.Metrics.fontUi
        font.pixelSize: Math.round(Design.Metrics.textHeading * Appearance.textScale)
        font.weight: Design.Metrics.weightBody
        elide: Text.ElideRight
    }
}
