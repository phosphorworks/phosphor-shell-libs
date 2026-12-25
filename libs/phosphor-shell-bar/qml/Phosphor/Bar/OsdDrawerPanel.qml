// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Chip-anchored OSD content inside the bar drawer.
//
// Level kinds (volume, brightness, keyboard, micLevel) show an icon, a meter and a number.
// Stateful kinds (mic, caps) show an icon and a name. The color of the icon shows on and off.
// A power profile shows its name (`text`) in a chip.
// A track that starts shows its title (`text`) and its artist (`subtext`).
// The kind `text` shows one line (`text`) with an `icon`.

import QtQuick
import Phosphor.Design as Design
import Phosphor.Widgets as Widgets
import "DesignIcons.js" as DesignIcons

Item {
    id: root

    property string kind: "volume"
    property int value: 0
    property bool active: false
    property string text
    property string subtext
    // The icon of the kind `text`: a name of Phosphor.Design, or one that a
    // service gives, such as "audio-headphones".
    property string icon
    // The identifier of a power profile, for its icon.
    property string profile

    readonly property bool _named: kind === "mic" || kind === "caps" || kind === "profile" || kind === "track" || kind === "text"
    readonly property bool _wide: kind === "profile" || kind === "track" || kind === "text"
    // The sound is off: the display is quiet, as the meter is empty.
    readonly property bool _muted: _iconName === "volumeMute" || kind === "micLevel" && value <= 0
    readonly property real _fraction: Math.max(0, Math.min(1, value / 100))
    readonly property string _iconName: {
        switch (kind) {
        case "brightness":
            return "sun";
        case "keyboard":
            return "keyboard";
        case "mic":
            return active ? "microphone" : "micOff";
        case "micLevel":
            return value > 0 ? "microphone" : "micOff";
        case "caps":
            return "capsLock";
        case "track":
            return "music";
        case "text":
            return Object.prototype.hasOwnProperty.call(Design.Icons.set, icon) ? icon : Widgets.IconNames.ofDesign(icon) || DesignIcons.named(icon, "info");
        case "profile":
            return profile === "power-saver" ? "leaf" : profile === "performance" ? "bolt" : "battery";
        }
        if (value <= 0)
            return "volumeMute";
        return value < 50 ? "volumeLow" : "volume";
    }
    readonly property string _name: kind === "mic" ? qsTr("Microphone") : kind === "caps" ? qsTr("Caps Lock") : kind === "profile" ? qsTr("Power profile") : kind === "text" ? _line : text
    // The row has one line, and a script can give a text with more.
    readonly property string _line: text.replace(/\s+/g, " ").trim()
    // The name of a level for a screen reader, which cannot see the icon.
    readonly property string _levelName: {
        switch (kind) {
        case "brightness":
            return qsTr("Brightness");
        case "keyboard":
            return qsTr("Keyboard light");
        case "micLevel":
            return qsTr("Microphone");
        }
        return qsTr("Volume");
    }
    readonly property bool _stateful: kind === "mic" || kind === "caps"
    readonly property string _chipTone: profile === "power-saver" ? "success" : profile === "performance" ? "accent" : "neutral"
    readonly property color _iconColor: {
        if (kind === "caps")
            return active ? Design.Theme.warning : Design.Theme.muted;
        if (kind === "mic")
            return active ? Design.Theme.accent : Design.Theme.muted;
        if (kind === "profile")
            return profile === "power-saver" ? Design.Theme.success : Design.Theme.accent;
        if (kind === "track" || kind === "text")
            return Design.Theme.accent;
        return _muted ? Design.Theme.muted : Design.Theme.text;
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
            color: root._iconColor
            objectName: "osdIcon"
        }

        Column {
            anchors.verticalCenter: parent.verticalCenter
            visible: root._named
            width: Math.max(0, row.width - 2 * Design.Metrics.pad - glyph.width - row.spacing - (stateChip.visible ? stateChip.width + row.spacing : 0))
            spacing: Design.Metrics.space2

            Text {
                objectName: "osdName"
                Accessible.name: !root._stateful ? text : root.active ? qsTr("%1, on").arg(text) : qsTr("%1, off").arg(text)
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
                visible: root.kind === "track" && root.subtext !== ""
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
            visible: root.kind === "profile"
            text: root.text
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
            objectName: "osdNumber"
            Accessible.name: root._muted ? qsTr("%1, off").arg(root._levelName) : qsTr("%1, %2").arg(root._levelName).arg(text)
            text: Math.round(root._fraction * 100)
            color: root._muted ? Design.Theme.muted : Design.Theme.text
            font.family: Design.Metrics.fontMono
            font.pixelSize: Design.Metrics.textLabel
            font.weight: Design.Metrics.weightBody
        }
    }
}
