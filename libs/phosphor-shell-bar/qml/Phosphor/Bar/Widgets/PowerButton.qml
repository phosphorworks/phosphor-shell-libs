// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.Bar.PowerButton, opens the chip-anchored power panel.

import QtQuick
import Phosphor.Design as Design

Item {
    id: root

    property bool expanded: false

    /// True while the keyboard is on the chip, so a host knows that a key activated it and not a pointer.
    readonly property bool keyboardFocus: chip.visualFocus

    signal activated

    implicitWidth: chip.implicitWidth
    implicitHeight: chip.implicitHeight

    Design.BarChip {
        id: chip

        anchors.centerIn: parent
        text: qsTr("Power")
        icons: ["power"]
        active: root.expanded
        onClicked: root.activated()
    }
}
