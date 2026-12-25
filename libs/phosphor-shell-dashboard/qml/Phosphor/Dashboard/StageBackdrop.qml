// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Shapes
import Phosphor.Design as Design
import Phosphor.Theme

// The ground of the stage. It covers the desktop and keeps the bar cutout clear.
//
// A shape, not a Canvas. A Canvas paints into an image of its own size, and
// this item fills the screen: at 3840x2160 that is a 33 MB image in memory
// and a texture of the same size for each time Stage opens, to show one
// color with a hole. Two rectangles with the odd-even fill rule give the
// same picture from a few triangles.
Shape {
    id: root
    property rect bar
    property real radius: Appearance.radius
    property color tint: Design.Theme.desktop
    readonly property real cutRadius: Math.max(0, Math.min(radius, bar.width / 2, bar.height / 2))

    preferredRendererType: Shape.CurveRenderer
    // The odd-even rule fills the part of the bar that is outside the item,
    // because only one of the two rectangles covers it. Nothing of this item
    // shows outside its own rectangle.
    clip: true

    ShapePath {
        strokeColor: "transparent"
        strokeWidth: -1
        fillColor: root.tint
        fillRule: ShapePath.OddEvenFill

        PathRectangle {
            x: 0
            y: 0
            width: root.width
            height: root.height
        }
        PathRectangle {
            x: root.bar.x
            y: root.bar.y
            width: Math.max(0, root.bar.width)
            height: Math.max(0, root.bar.height)
            radius: root.cutRadius
        }
    }
}
