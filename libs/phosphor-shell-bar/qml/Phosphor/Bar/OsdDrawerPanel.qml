// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Chip-anchored OSD content inside the bar drawer.
//
// Level kinds (volume, brightness) show an icon, meter and monospace number.
// Stateful kinds (mic, caps) show an icon, name and an On/Off chip.

import QtQuick
import Phosphor.Design as Design

Item {
    id: root

    property string kind: "volume"
    property int value: 0
    property bool active: false

    readonly property bool _stateful: kind === "mic" || kind === "caps"
    readonly property real _fraction: Math.max(0, Math.min(1, value / 100))
    readonly property string _iconName: {
        if (kind === "brightness")
            return "sun";
        if (kind === "mic")
            return active ? "microphone" : "micOff";
        if (kind === "caps")
            return "capsLock";
        if (value <= 0)
            return "volumeMute";
        return value < 50 ? "volumeLow" : "volume";
    }
    readonly property string _stateLabel: {
        if (kind === "mic")
            return qsTr("Microphone");
        if (kind === "caps")
            return qsTr("Caps Lock");
        return "";
    }

    width: 240
    implicitWidth: 240
    implicitHeight: row.implicitHeight

    Row {
        id: row

        width: root.width
        height: implicitHeight
        padding: Design.Metrics.pad
        topPadding: Design.Metrics.space8
        spacing: Design.Metrics.gapLoose

        Design.Icon {
            id: glyph

            anchors.verticalCenter: parent.verticalCenter
            name: root._iconName
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: root._stateful
            width: Math.max(0, row.width - 2 * Design.Metrics.pad - glyph.width - stateChip.width - 2 * row.spacing)
            text: root._stateLabel
            color: Design.Theme.text
            elide: Text.ElideRight
            font.family: Design.Metrics.fontUi
            font.pixelSize: Design.Metrics.textBody
            font.weight: Design.Metrics.weightStrong
        }

        Design.Chip {
            id: stateChip

            anchors.verticalCenter: parent.verticalCenter
            visible: root._stateful
            text: root.active ? qsTr("On") : qsTr("Off")
            tone: root.active ? "accent" : "neutral"
        }

        Design.Meter {
            visible: !root._stateful
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, row.width - 2 * Design.Metrics.pad - glyph.width - numberLabel.width - 2 * row.spacing)
            value: root._fraction
        }

        Text {
            id: numberLabel

            anchors.verticalCenter: parent.verticalCenter
            visible: !root._stateful
            width: 28
            horizontalAlignment: Text.AlignRight
            text: Math.round(root._fraction * 100)
            color: Design.Theme.text
            font.family: Design.Metrics.fontMono
            font.pixelSize: Design.Metrics.textLabel
        }
    }
}
