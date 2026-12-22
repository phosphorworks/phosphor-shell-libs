// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.Bar.Media, now-playing from MPRIS.
//
// Self-contained: owns an MprisHost and follows the first player (MPRIS
// exposes no "active player", so player 0 is used). Shows the artwork and a
// small visualizer. The tooltip and the accessible name have the track. A click
// with either button opens the media panel, which has the transport of each
// player. Collapses to zero width when no player is present or it has no track
// metadata.

import QtQuick
import Phosphor.Design as Design
import Phosphor.Shell
import Phosphor.Theme
import Phosphor.Widgets
import Phosphor.Service.Mpris

BarWidget {
    id: root

    /// Relayed by BarController as BarRegistry.widgetActivated("media").
    /// See Network.qml for why this is declared per widget rather than on
    /// BarWidget.
    signal activated

    property bool expanded: false
    // With little room, the chip shows the artwork alone.
    property real maximumWidth: 10000
    readonly property real minimumWidth: available ? artwork.width + 2 * Design.Metrics.space10 : 0
    readonly property bool _visualizerFits: maximumWidth >= minimumWidth + Design.Metrics.iconGap + bars.width

    // The spectrum of the sound. It is captured only while the bars show a track that plays.
    property var spectrum: AudioSpectrum
    property var _registeredSpectrum: null
    // The name of the screen of the bar, and true while the bar is over the full screen windows. The
    // slot sets them.
    property string screenName: ""
    property bool raised: false
    // The screens where a full screen window covers the bar. The overview shows the bar.
    property var fullscreenOutputs: {
        if (live?.overviewActive)
            return [];
        return live?.fullscreenOutputsKnown ? live.fullscreenOutputs : Toplevels.fullscreenOutputs;
    }
    // The live state of the compositor, when the program has it.
    property QtObject live: typeof CompositorLive !== "undefined" ? CompositorLive : null
    // The bars move only while the user can see them.
    readonly property bool _moves: Appearance.motion && bars.visible && (raised || !fullscreenOutputs.includes(screenName)) && Window.window !== null && Window.window.visible
    readonly property bool _analyzing: isPlaying && _moves

    function _updateAnalyzer(): void {
        if (_registeredSpectrum && _registeredSpectrum !== spectrum)
            _registeredSpectrum.setActive(root, false);
        _registeredSpectrum = spectrum;
        if (spectrum)
            spectrum.setActive(root, _analyzing);
    }
    onSpectrumChanged: _updateAnalyzer()
    on_AnalyzingChanged: _updateAnalyzer()
    Component.onCompleted: _updateAnalyzer()
    Component.onDestruction: if (_registeredSpectrum)
        _registeredSpectrum.setActive(root, false)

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
    property string trackTitle: root.player ? root.player.trackTitle : ""
    property string trackArtist: root.player ? root.player.trackArtist : ""
    property bool isPlaying: root.player ? root.player.isPlaying : false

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
    contentWidth: chip.implicitWidth
    contentHeight: chip.implicitHeight

    Design.BarChip {
        id: chip

        objectName: "mediaButton"
        anchors.centerIn: parent
        text: qsTr("Media")
        // Not in `text`: a title with an ampersand would become a shortcut.
        Accessible.name: root._label === "" ? qsTr("Media") : qsTr("Media, %1: %2", "state of the player: track").arg(root._stateWord).arg(root._label)
        active: root.expanded
        onClicked: root.activated()

        Design.Artwork {
            id: artwork

            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            size: 20
            radius: Design.Metrics.radiusInner
            source: root.player ? root.player.trackArtUrl : ""
            Accessible.ignored: true
        }
        Design.Visualizer {
            id: bars

            objectName: "mediaSpectrum"
            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            width: 44
            height: 16
            count: 10
            visible: Appearance.visualizer !== "off" && root._visualizerFits
            running: root.isPlaying
            animated: root._moves
            // With no level, the item shows a signal of its own. So a track that plays has bars
            // also where the sound cannot be captured, and a paused track is a low row of dots.
            // Another bar can keep the capture on, so bars out of view do not read the samples.
            levels: !root.isPlaying ? [0] : root._moves ? root.spectrum?.samples ?? [] : []
            Accessible.ignored: true
        }
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: root.activated()
    }
    BarTip {
        parent: chip
        shown: chip.hovered && !root.expanded
        text: root._label
    }
}
