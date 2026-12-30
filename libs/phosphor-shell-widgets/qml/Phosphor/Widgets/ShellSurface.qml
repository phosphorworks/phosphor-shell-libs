// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The ground of a shell surface: one color, a border and a shadow. The design
// uses the spectrum only on the edge of the shell body, so it is not here.
import QtQuick
import QtQuick.Effects
import Phosphor.Theme

Rectangle {
    id: root
    property real railT: 0.5
    property bool shadowed: true
    radius: Appearance.radius
    color: Appearance.glassSurface
    border.width: 1
    border.color: Appearance.outline
    RectangularShadow {
        id: drop
        anchors.fill: parent
        z: -1
        visible: root.shadowed
        radius: root.radius
        blur: 55
        offset: Qt.vector2d(0, 22)
        color: Qt.alpha(Qt.darker(Appearance.recess, 1.5), Appearance.light ? 0.25 : 0.5)

        // Else each surface that goes leaves an item behind.
        ShadowMaterialOwner {
            shadow: drop
        }
    }
}
