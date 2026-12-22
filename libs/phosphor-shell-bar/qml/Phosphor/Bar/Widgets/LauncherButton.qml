// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

Design.BarChip {
    id: root

    property bool expanded: false

    signal activated

    text: qsTr("Launcher")
    active: expanded
    onClicked: activated()

    Design.Icon {
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        name: "phosphor"
        size: Design.Metrics.iconLarge - 2
        color: Design.Theme.cyan
    }

    BarTip {
        parent: root
        shown: root.hovered
        text: root.text
    }
}
