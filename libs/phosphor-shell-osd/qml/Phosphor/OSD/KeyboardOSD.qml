// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.OSD.KeyboardOSD, the keyboard light on-screen display.
//
// An OSDCard with a keyboard glyph and a progress bar. `value` is the
// brightness percentage (0..100).

import QtQuick
import Phosphor.Widgets

OSDCard {
    id: osd

    // Brightness percentage 0..100, set by OSDHost.
    property real value: 0
    // Unused here; present so OSDHost can set it generically.
    property bool active: false

    edge: OSDCard.Right
    label: qsTr("Keyboard light")
    showProgress: true
    progress: value / 100

    icon: Component {
        ShellIcon {
            implicitWidth: 30
            implicitHeight: 30
            source: "input-keyboard"
        }
    }
}
