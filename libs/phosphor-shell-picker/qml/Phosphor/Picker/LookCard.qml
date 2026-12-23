// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// A group of settings with its name at the top. Each row has a line above it.
Rectangle {
    id: root
    property string text: ""
    default property alias content: column.data
    width: parent ? parent.width : implicitWidth
    implicitHeight: column.implicitHeight + 2 * Design.Metrics.padCard
    radius: Design.Metrics.radiusCard
    color: Design.Theme.card
    border.width: Design.Metrics.lineWidth
    border.color: Design.Theme.line

    Column {
        id: column
        x: Design.Metrics.padCard
        y: Design.Metrics.padCard
        width: parent.width - 2 * Design.Metrics.padCard
        spacing: Design.Metrics.gap
        // The name is the first child, so that also the first row has its line.
        LookText {
            width: parent.width
            text: root.text
            size: Design.Metrics.textHeading
            strong: true
            Accessible.role: Accessible.Heading
        }
    }
}
