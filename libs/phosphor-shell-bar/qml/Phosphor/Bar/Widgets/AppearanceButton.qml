// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import Phosphor.Theme
import Phosphor.Design as Design
import Phosphor.Widgets

AbstractButton {
    id: root
    Keys.forwardTo: Design.HeldKeys

    signal activated
    implicitWidth: 29
    implicitHeight: 29
    Accessible.name: qsTr("Customize shell")
    onClicked: activated()
    background: Item {
        HoverCover {
            objectName: "appearanceHover"
            radius: Design.Metrics.radiusControl - 2
            shown: root.enabled && root.hovered
        }
    }
    contentItem: Text {
        // No weight: a symbol has none.
        text: "◈"
        color: Appearance.stops[2]
        font.family: Tokens.font_family_ui
        font.pixelSize: 19
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
