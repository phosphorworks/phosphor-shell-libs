// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The track that plays, with its two controls. The media panel has the rest.

import QtQuick
import Phosphor.Design as Design

Rectangle {
    id: root

    property var player: null

    implicitHeight: 56
    visible: root.player !== null && root.player.trackTitle !== ""
    radius: Design.Metrics.radiusCard
    color: Design.Theme.field

    Design.Artwork {
        id: cover

        x: Design.Metrics.space8
        anchors.verticalCenter: parent.verticalCenter
        size: 40
        source: root.player?.trackArtUrl ?? ""
    }

    Text {
        objectName: "trackTitle"
        anchors.left: cover.right
        anchors.leftMargin: Design.Metrics.space10
        anchors.right: transport.left
        anchors.rightMargin: Design.Metrics.space8
        anchors.verticalCenter: parent.verticalCenter
        text: root.player?.trackTitle ?? ""
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: Design.Theme.text
        font.family: Design.Metrics.fontUi
        font.pixelSize: Design.Metrics.textBody
        font.weight: Design.Metrics.weightStrong
        Accessible.name: [text, root.player?.trackArtist ?? ""].filter(part => part !== "").join(", ")
    }

    Row {
        id: transport

        anchors.right: parent.right
        anchors.rightMargin: Design.Metrics.space8
        anchors.verticalCenter: parent.verticalCenter

        Design.IconButton {
            objectName: "trackPlay"
            iconName: root.player?.isPlaying ? "pause" : "play"
            text: root.player?.isPlaying ? qsTr("Pause") : qsTr("Play")
            enabled: root.player !== null && root.player.canControl && (root.player.isPlaying ? root.player.canPause : root.player.canPlay)
            opacity: enabled ? 1 : Design.Theme.disabled
            onClicked: root.player.togglePlaying()
        }
        Design.IconButton {
            objectName: "trackNext"
            iconName: "next"
            text: qsTr("Next track")
            enabled: root.player !== null && root.player.canControl && root.player.canGoNext
            opacity: enabled ? 1 : Design.Theme.disabled
            onClicked: root.player.next()
        }
    }
}
