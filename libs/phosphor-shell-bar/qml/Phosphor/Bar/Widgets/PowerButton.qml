// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.Bar.PowerButton, opens the chip-anchored power panel.

import QtQuick
import Phosphor.Bar
import Phosphor.Design as Design

Item {
    id: root

    property bool expanded: false

    /// True while `activated` comes from a pointer. A key and a command leave it false.
    readonly property bool pointerPress: watch.byPointer || root.pointerRelayed
    /// The bar sets this while it relays the press of a pointer in its overflow menu.
    property bool pointerRelayed: false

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

    PointerWatch {
        id: watch
    }
}
