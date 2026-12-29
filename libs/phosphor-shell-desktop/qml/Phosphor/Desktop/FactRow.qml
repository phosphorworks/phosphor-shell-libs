// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import Phosphor.Design

// A row of a SettingGroup with a name and a text, for example "Folder" and a path. Both wrap.
// `exact` is for a command or a path. Each character shows as it is, with no ligature, and in the order in which it
// runs: without the override, letters that go from right to left change the order of the words. The app gives a text
// with no direction marks, so nothing in it can end the override.
//
// In a high row, the name is at the top, so the user sees which text it is. Only the name can be cut.
SettingRow {
    id: root

    property string label
    property string value
    property bool exact: false

    // A high letter covers nothing of the other rows. The space of this row is still free for it.
    clip: true
    Accessible.name: label
    Accessible.description: value

    Item {
        id: line

        width: root.width
        height: Math.max(name.height, content.height)

        // The override from left to right. As plain characters here, they would change the order of this source.
        readonly property string _start: String.fromCharCode(0x202D)
        readonly property string _end: String.fromCharCode(0x202C)
        readonly property bool _isHigh: height > 3 * Metrics.rowHeight

        Text {
            id: name

            y: line._isHigh ? 0 : Math.round((line.height - height) / 2)
            width: parent.width - content.width - Metrics.space8
            text: root.label
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            // It can come from a file. It stays beside its text, and nothing of it covers the text.
            maximumLineCount: 4
            elide: Text.ElideRight
            clip: true
            color: Theme.text
            font.family: Metrics.fontUi
            font.pixelSize: Metrics.textBody
            font.weight: Metrics.weightBody
            Accessible.ignored: true
        }

        Text {
            id: content

            anchors.right: parent.right
            y: line._isHigh ? 0 : Math.round((line.height - height) / 2)
            width: Math.min(implicitWidth, 290)
            text: root.exact ? line._start + root.value + line._end : root.value
            horizontalAlignment: Text.AlignLeft
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: Theme.muted
            font.family: root.exact ? Metrics.fontMono : Metrics.fontUi
            font.pixelSize: root.exact ? Metrics.textLabel : Metrics.textBody
            font.weight: Metrics.weightBody
            font.features: root.exact ? ({
                    "liga": 0,
                    "calt": 0
                }) : ({})
            Accessible.ignored: true
        }
    }
}
