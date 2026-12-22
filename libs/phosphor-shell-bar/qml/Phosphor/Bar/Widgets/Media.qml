// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.Bar.Media, now-playing from MPRIS.
//
// Self-contained: owns an MprisHost and follows the first player (MPRIS
// exposes no "active player", so player 0 is used). Shows a note icon, the
// title and a small visualizer. A click with either button opens the media
// panel, which has the transport of each player. Collapses to zero width when
// no player is present or it has no track metadata.

import QtQuick
import Phosphor.Theme
import Phosphor.Widgets
import Phosphor.Service.Mpris

BarWidget {
    id: root

    /// Relayed by BarController as BarRegistry.widgetActivated("media").
    /// See Network.qml for why this is declared per widget rather than on
    /// BarWidget.
    signal activated

    property bool narrow: false
    readonly property int maxTitleWidth: 135

    MprisHost {
        id: host
    }

    // Re-evaluated when playerCount changes; the metadata properties below
    // carry their own NOTIFY so the readout tracks the current track.
    // Typed so QML nulls it automatically if the player is destroyed.
    // Safe against count-neutral replacement (unlike a nodeAt(0) pattern):
    // MprisHost emits playerCountChanged on every add AND remove
    // individually, so even an ownership transfer (remove+add, count
    // N->N-1->N) notifies twice and this binding re-resolves each time.
    readonly property MprisPlayer player: host.playerCount > 0 ? host.playerAt(0) : null
    readonly property string trackTitle: root.player ? root.player.trackTitle : ""
    readonly property string trackArtist: root.player ? root.player.trackArtist : ""
    readonly property bool isPlaying: root.player ? root.player.isPlaying : false

    // Artist and title joined the same way the visible label joins them, so
    // a track with no artist does not announce a doubled space.
    // Join only when both halves are present: a player publishing an artist
    // with no title (reachable, since `available` accepts either alone) would
    // otherwise render a dangling separator.
    readonly property string _label: {
        if (root.trackArtist.length > 0 && root.trackTitle.length > 0)
            return root.trackArtist + " · " + root.trackTitle;
        return root.trackTitle.length > 0 ? root.trackTitle : root.trackArtist;
    }

    // MPRIS has three states, so a stopped player should not announce as
    // merely paused.
    readonly property string _stateWord: {
        if (root.isPlaying)
            return qsTr("Playing");
        if (root.player && root.player.playbackState === MprisPlayer.Stopped)
            return qsTr("Stopped");
        return qsTr("Paused");
    }

    available: Appearance.media && root.player !== null && (root.trackTitle.length > 0 || root.trackArtist.length > 0)
    contentWidth: row.implicitWidth
    contentHeight: row.implicitHeight

    Accessible.role: Accessible.Indicator
    Accessible.name: root._label.length > 0 ? root._stateWord + " " + root._label : root._stateWord

    Row {
        id: row

        spacing: Tokens.spacing_xs

        ShellIcon {
            width: 14
            height: 14
            source: "audio-x-generic"
            isMask: true
            color: Appearance.muted
            anchors.verticalCenter: parent.verticalCenter
        }

        Text {
            // Folded into the root's Accessible.name already; QQuickText
            // exposes itself as its own StaticText node, so without this
            // assistive tech reads the composed name and then re-reads
            // this fragment.
            Accessible.ignored: true
            visible: !root.narrow
            text: root.trackTitle
            color: Appearance.muted
            font.pixelSize: Math.round((10) * Appearance.textScale)
            font.family: Tokens.font_family_ui
            elide: Text.ElideRight
            // Setting width below the natural implicitWidth triggers the
            // elide; implicitWidth is intrinsic so there is no binding loop.
            width: Math.min(implicitWidth, root.maxTitleWidth)
            anchors.verticalCenter: parent.verticalCenter
        }
        SpectrumVisualizer {
            width: 32
            height: 18
            anchors.verticalCenter: parent.verticalCenter
            style: "bars"
            visible: Appearance.visualizer !== "off"
            playing: root.isPlaying
        }
    }

    MouseArea {
        objectName: "mediaButton"
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: Qt.PointingHandCursor

        // The root tells the track and its state. This area is the control:
        // its press action opens the panel, as a click does.
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Media")
        Accessible.onPressAction: root.activated()

        onClicked: root.activated()
    }
}
