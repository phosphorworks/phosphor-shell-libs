// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Theme

// The track that plays, on the plain ground, with its buttons. The user can
// stop the sound and not unlock.
RowLayout {
    id: root
    property var player: null
    readonly property bool controllable: player !== null && player.canControl
    spacing: Design.Metrics.gap
    Design.Artwork {
        size: Design.Metrics.fieldHeight
        source: root.player ? root.player.trackArtUrl : ""
    }
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 0
        Text {
            Layout.fillWidth: true
            text: root.player ? (root.player.trackTitle || root.player.identity) : ""
            textFormat: Text.PlainText
            color: Design.Theme.text
            font.family: Design.Metrics.fontUi
            font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
            font.weight: Design.Metrics.weightStrong
            elide: Text.ElideRight
        }
        Text {
            Layout.fillWidth: true
            visible: text !== ""
            text: root.player ? root.player.trackArtist : ""
            textFormat: Text.PlainText
            color: Design.Theme.muted
            font.family: Design.Metrics.fontUi
            font.pixelSize: Math.round(Design.Metrics.textLabel * Appearance.textScale)
            font.weight: Design.Metrics.weightBody
            elide: Text.ElideRight
        }
    }
    Row {
        Design.IconButton {
            objectName: "lockPrevious"
            iconName: "previous"
            text: qsTr("Previous track")
            enabled: root.controllable && root.player.canGoPrevious
            opacity: enabled ? 1 : Design.Theme.disabled
            onClicked: root.player.previous()
        }
        Design.IconButton {
            objectName: "lockPlay"
            iconName: root.player && root.player.isPlaying ? "pause" : "play"
            text: root.player && root.player.isPlaying ? qsTr("Pause") : qsTr("Play")
            enabled: root.controllable && (root.player.isPlaying ? root.player.canPause : root.player.canPlay)
            opacity: enabled ? 1 : Design.Theme.disabled
            onClicked: root.player.togglePlaying()
        }
        Design.IconButton {
            objectName: "lockNext"
            iconName: "next"
            text: qsTr("Next track")
            enabled: root.controllable && root.player.canGoNext
            opacity: enabled ? 1 : Design.Theme.disabled
            onClicked: root.player.next()
        }
    }
}
