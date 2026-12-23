// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// The content of a page when its list is off or empty: one dim icon. `text`
// is its name for a screen reader.
Item {
    property string icon: ""
    property string text: ""

    width: parent ? parent.width : 0
    implicitHeight: Design.Metrics.rowHeight
    Accessible.role: Accessible.StaticText
    Accessible.name: text

    Design.Icon {
        anchors.centerIn: parent
        name: parent.icon
        size: Design.Metrics.iconLarge
        color: Design.Theme.muted
        opacity: Design.Theme.disabled
    }
}
