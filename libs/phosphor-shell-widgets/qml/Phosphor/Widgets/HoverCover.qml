// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// The look of the pointer on a control: a cover on what is below it, also on a selected control. Set
// `shown` only while a click does something.
Rectangle {
    property bool shown: false

    anchors.fill: parent
    color: shown ? Design.Theme.hover : "transparent"

    Behavior on color {
        Design.Tint {}
    }
}
