// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Effects

// Cuts its content to a rounded rectangle with a smooth edge. `clip` of an item cuts to a rectangle only.
//
//   RoundClip {
//       radius: 7
//       Image { anchors.fill: parent }
//   }
Item {
    id: root
    property real radius: 0
    // False draws the content with no layer, for example while there is no picture.
    property bool active: true
    clip: true
    // The software renderer has no effects. It shows square corners.
    layer.enabled: active && GraphicsInfo.api !== GraphicsInfo.Software
    layer.effect: MultiEffect {
        maskEnabled: true
        maskSource: corners
        // The default threshold fills each pixel that a corner touches. These
        // values keep the full radius with a smooth edge.
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1
    }
    Rectangle {
        id: corners
        anchors.fill: parent
        radius: root.radius
        visible: false
        layer.enabled: root.layer.enabled
        // Keeps the edge smooth while a parent scales the item.
        layer.smooth: true
    }
}
