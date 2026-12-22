// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Chip-anchored OSD content inside the bar drawer.
//
// Level kinds (volume, brightness, keyboard) show an icon, a meter and a number.
// Stateful kinds (mic, caps) show an icon, a name and an On/Off chip.
// A power profile shows its name (`text`) in the chip, and `subtext` is the power source.
// A track that starts shows its title (`text`) and its artist (`subtext`).

import QtQuick
import Phosphor.Design as Design

Item {
    id: root

    property string kind: "volume"
    property int value: 0
    property bool active: false
    property string text
    property string subtext
    // The identifier of a power profile, for its icon.
    property string profile

    readonly property bool _named: kind === "mic" || kind === "caps" || kind === "profile" || kind === "track"
    readonly property bool _wide: kind === "profile" || kind === "track"
    readonly property real _fraction: Math.max(0, Math.min(1, value / 100))
    readonly property string _iconName: {
        switch (kind) {
        case "brightness":
            return "sun";
        case "keyboard":
            return "keyboard";
        case "mic":
            return active ? "microphone" : "micOff";
        case "caps":
            return "capsLock";
        case "track":
            return "music";
        case "profile":
            return profile === "power-saver" ? "leaf" : profile === "performance" ? "bolt" : "battery";
        }
        if (value <= 0)
            return "volumeMute";
        return value < 50 ? "volumeLow" : "volume";
    }
    readonly property string _name: kind === "mic" ? qsTr("Microphone") : kind === "caps" ? qsTr("Caps Lock") : kind === "profile" ? qsTr("Power profile") : text
    readonly property string _chipText: kind === "profile" ? text : kind === "track" ? qsTr("Playing") : active ? qsTr("On") : qsTr("Off")
    readonly property string _chipTone: {
        if (kind === "profile")
            return profile === "power-saver" ? "success" : profile === "performance" ? "accent" : "neutral";
        return kind === "track" || active ? "accent" : "neutral";
    }

    width: _wide ? 280 : 240
    implicitWidth: _wide ? 280 : 240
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

        Column {
            anchors.verticalCenter: parent.verticalCenter
            visible: root._named
            width: Math.max(0, row.width - 2 * Design.Metrics.pad - glyph.width - stateChip.width - 2 * row.spacing)
            spacing: Design.Metrics.space2

            Text {
                objectName: "osdName"
                width: parent.width
                text: root._name
                textFormat: Text.PlainText
                color: Design.Theme.text
                elide: Text.ElideRight
                font.family: Design.Metrics.fontUi
                font.pixelSize: Design.Metrics.textBody
                font.weight: Design.Metrics.weightStrong
            }

            Text {
                objectName: "osdSubtext"
                width: parent.width
                visible: root._wide && root.subtext !== ""
                text: root.subtext
                textFormat: Text.PlainText
                color: Design.Theme.muted
                elide: Text.ElideRight
                font.family: Design.Metrics.fontUi
                font.pixelSize: Design.Metrics.textCaption
                font.weight: Design.Metrics.weightBody
            }
        }

        Design.Chip {
            id: stateChip

            anchors.verticalCenter: parent.verticalCenter
            objectName: "osdChip"
            visible: root._named
            text: root._chipText
            tone: root._chipTone
        }

        Design.Meter {
            objectName: "osdMeter"
            visible: !root._named
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, row.width - 2 * Design.Metrics.pad - glyph.width - numberLabel.width - 2 * row.spacing)
            value: root._fraction
        }

        Text {
            id: numberLabel

            anchors.verticalCenter: parent.verticalCenter
            visible: !root._named
            width: 28
            horizontalAlignment: Text.AlignRight
            text: Math.round(root._fraction * 100)
            color: Design.Theme.text
            font.family: Design.Metrics.fontMono
            font.pixelSize: Design.Metrics.textLabel
        }
    }
}
