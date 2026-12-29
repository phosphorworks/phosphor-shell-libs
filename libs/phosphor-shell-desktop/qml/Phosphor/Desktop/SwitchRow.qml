// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// A row of a SettingGroup with a switch. A long text wraps, because the dialog has no other place for it.
SettingRow {
    id: root

    property string label
    property alias checked: toggle.checked

    signal toggled

    Accessible.name: label

    Item {
        width: root.width
        height: Math.max(name.height, toggle.height)

        Text {
            id: name

            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - toggle.width - Metrics.space16
            text: root.label
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: Theme.text
            font.family: Metrics.fontUi
            font.pixelSize: Metrics.textBody
            font.weight: Metrics.weightBody
            Accessible.ignored: true
        }

        Style.Switch {
            id: toggle

            objectName: "switch"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            Accessible.name: root.label
            onToggled: root.toggled()
        }
    }
}
