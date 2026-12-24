// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.Bar.MediaPanel, the media chip's panel.
//
// The panel shows one MPRIS player: the cover, the track, a picture of the
// sound, the position and the transport. With more than one player on the bus,
// a selector at the top changes the player.
//
// Each control follows the player's own capability (canGoNext, canSeek, ...).
// MPRIS players publish these and mean them: a radio stream has no previous
// track, and a button that looks live and does nothing is worse than one that
// is visibly unavailable.

import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets
import Phosphor.Service.Mpris

Item {
    id: root

    property real railT: 0.5
    property bool inDrawer: false
    // The players on the bus. A test gives its own list.
    property var players: {
        const list = [];
        for (let i = 0; i < mprisHost.playerCount; ++i)
            list.push(mprisHost.playerAt(i));
        return list;
    }
    property var spectrum: AudioSpectrum
    // The player that the user selected. Until then, the panel shows the first
    // player that plays, or the first player.
    property QtObject selectedPlayer: null
    readonly property QtObject player: root.players.indexOf(root.selectedPlayer) >= 0 ? root.selectedPlayer : (root.players.find(item => item.isPlaying) ?? root.players[0] ?? null)
    readonly property bool playing: root.player !== null && root.player.isPlaying
    readonly property bool _controllable: root.player !== null && root.player.canControl
    readonly property string _style: Appearance.visualizer
    readonly property real _inner: root.width - 2 * Design.Metrics.pad
    readonly property bool _analyzing: root.playing && picture.visible && Appearance.motion
    property var _registeredSpectrum: null

    // Keep the player that the user operates. A pause must not show another player.
    function _keepPlayer(): void {
        root.selectedPlayer = root.player;
    }

    // The time as minutes and seconds, for a screen reader.
    function _time(seconds: real): string {
        const whole = Math.max(0, Math.floor(seconds));
        return Math.floor(whole / 60) + ":" + String(whole % 60).padStart(2, "0");
    }

    function _updateAnalyzer(): void {
        if (root._registeredSpectrum && root._registeredSpectrum !== root.spectrum)
            root._registeredSpectrum.setActive(root, false);
        root._registeredSpectrum = root.spectrum;
        if (root.spectrum)
            root.spectrum.setActive(root, root._analyzing);
    }

    implicitWidth: 316
    implicitHeight: content.implicitHeight
    onSpectrumChanged: _updateAnalyzer()
    on_AnalyzingChanged: _updateAnalyzer()
    Component.onCompleted: _updateAnalyzer()
    Component.onDestruction: if (root._registeredSpectrum)
        root._registeredSpectrum.setActive(root, false)

    // Named mprisHost, not host, so that no binding of a child finds a `host`
    // property of its own.
    MprisHost {
        id: mprisHost
    }

    ShellSurface {
        anchors.fill: parent
        visible: !root.inDrawer
        railT: root.railT
    }

    Column {
        id: content

        width: root.width
        padding: Design.Metrics.pad
        topPadding: root.inDrawer ? Design.Metrics.space8 : Design.Metrics.pad
        spacing: Design.Metrics.gapLoose

        // The names of many players are wider than the panel, and then the row scrolls.
        Flickable {
            width: root._inner
            height: selector.implicitHeight
            visible: root.players.length > 1
            contentWidth: selector.implicitWidth
            interactive: contentWidth > width
            boundsBehavior: Flickable.StopAtBounds
            clip: interactive

            Design.Segmented {
                id: selector

                objectName: "mediaPlayers"
                label: qsTr("Player")
                options: root.players.map((item, index) => ({
                            "value": index,
                            "text": item.identity || qsTr("Player")
                        }))
                onPicked: index => root.selectedPlayer = root.players[index]

                // Segmented writes `value` when the user picks an option.
                Binding {
                    target: selector
                    property: "value"
                    value: root.players.indexOf(root.player)
                    restoreMode: Binding.RestoreNone
                }
            }
        }

        Row {
            width: root._inner
            spacing: Design.Metrics.gapLoose
            visible: root.player !== null

            Design.Artwork {
                id: art

                size: 56
                source: root.player ? root.player.trackArtUrl : ""
            }

            Column {
                width: parent.width - art.width - (bars.visible ? bars.width + parent.spacing : 0) - parent.spacing
                anchors.verticalCenter: parent.verticalCenter
                spacing: Design.Metrics.space2

                Text {
                    objectName: "mediaTitle"
                    width: parent.width
                    text: root.player ? (root.player.trackTitle || root.player.identity) : ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Design.Theme.text
                    font.family: Design.Metrics.fontUi
                    font.pixelSize: Design.Metrics.textRow
                    font.weight: Design.Metrics.weightStrong
                }

                Text {
                    objectName: "mediaArtist"
                    width: parent.width
                    visible: text !== ""
                    text: root.player ? root.player.trackArtist : ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Design.Theme.muted
                    font.family: Design.Metrics.fontUi
                    font.pixelSize: Design.Metrics.textLabel
                    font.weight: Design.Metrics.weightBody
                }
            }

            // With no visualizer, the small bars show that the track plays.
            Design.Bars {
                id: bars

                anchors.verticalCenter: parent.verticalCenter
                visible: root._style === "off"
                running: root.playing && Appearance.motion
                color: root.playing ? Design.Theme.accent : Design.Theme.muted
            }
        }

        // A press changes the style, as the setting in Appearance does.
        T.AbstractButton {
            id: picture

            objectName: "mediaVisualizer"
            width: root._inner
            height: root._style === "halo" ? 96 : 56
            visible: root.player !== null && root._style !== "off"
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Visualizer")
            Accessible.description: ({
                    "bars": qsTr("Bars"),
                    "ribbon": qsTr("Ribbon"),
                    "halo": qsTr("Halo")
                })[root._style] ?? ""
            onClicked: {
                const styles = ["bars", "ribbon", "halo"];
                AppearanceStore.setValue("visualizer", styles[(styles.indexOf(root._style) + 1) % styles.length]);
            }

            background: Item {
                HoverCover {
                    objectName: "mediaVisualizerHover"
                    radius: Design.Metrics.radiusControl
                    shown: picture.enabled && picture.hovered
                }
            }

            contentItem: Design.Visualizer {
                style: root._style
                count: root._style === "halo" ? 64 : 40
                running: root.playing
                animated: Appearance.motion
                levels: root._analyzing && root.spectrum ? root.spectrum.samples : []
                Accessible.ignored: true
            }

            Design.FocusRing {
                target: picture
                around: Design.Metrics.radiusControl
            }
        }

        T.Slider {
            id: seek

            // The player publishes its position with a delay. The slider keeps the
            // value of the user until then.
            property real _asked: -1
            readonly property real _at: root.player ? root.player.position : 0
            readonly property real _length: root.player ? Math.max(1, root.player.length) : 1
            // The value that the panel gives the slider.
            readonly property real _shown: _asked >= 0 ? _asked : _at
            // Before that, the slider does not limit its value to the length.
            property bool _ready: false
            // The player at the start of a drag. The value is no position of another one.
            property var _pressedPlayer: null

            // Not a property: a new length changes `value` before a binding on `to`.
            function _isShown(): bool {
                return value === Math.max(from, Math.min(to, _shown));
            }

            function _send(): void {
                root._keepPlayer();
                _asked = value;
                settle.restart();
                root.player.setPosition(value);
            }

            objectName: "mediaPosition"
            width: root._inner
            implicitHeight: 22
            visible: root.player !== null && root.player.length > 0
            enabled: root._controllable && root.player.canSeek
            from: 0
            to: _length
            stepSize: 5
            snapMode: T.Slider.NoSnap
            // A screen reader changes the value with no moved signal, also of a disabled slider. Each other
            // value than the shown one comes from the user.
            onValueChanged: {
                if (pressed || !_ready || _isShown())
                    return;
                if (enabled)
                    _send();
                else
                    value = _shown;
            }
            onPressedChanged: {
                if (pressed)
                    _pressedPlayer = root.player;
                else if (enabled && root.player === _pressedPlayer && !_isShown())
                    _send();
            }
            Component.onCompleted: _ready = true
            // The old length can limit the position of a new player.
            onToChanged: if (!pressed)
                value = _shown
            on_AtChanged: if (!settle.running)
                _asked = -1

            Accessible.name: qsTr("Position")
            // Not from `to`: its new value changes `value`, and the text would then change while it is read.
            Accessible.description: qsTr("%1 of %2").arg(root._time(value)).arg(root._time(_length))

            Binding {
                target: seek
                property: "value"
                value: seek._shown
                when: !seek.pressed
                restoreMode: Binding.RestoreNone
            }

            Timer {
                id: settle

                interval: 1000
                onTriggered: seek._asked = -1
            }

            Connections {
                target: root
                function onPlayerChanged(): void {
                    settle.stop();
                    seek._asked = -1;
                }
            }

            background: Rectangle {
                radius: Design.Metrics.radiusControl - 2
                color: Design.Theme.track

                Rectangle {
                    width: Math.max(parent.radius * 2, seek.visualPosition * parent.width)
                    height: parent.height
                    radius: parent.radius
                    visible: seek.visualPosition > 0
                    color: seek.enabled ? Design.Theme.accent : Design.Theme.muted
                }

                Rectangle {
                    anchors.fill: parent
                    radius: parent.radius
                    color: seek.enabled && seek.hovered ? Design.Theme.hover : "transparent"

                    Behavior on color {
                        Design.Tint {}
                    }
                }

                Design.FocusRing {
                    target: seek
                    around: parent.radius
                }
            }

            handle: Rectangle {
                x: Math.max(4, Math.min(seek.width - 8, seek.visualPosition * seek.width - 8))
                y: (seek.height - height) / 2
                visible: seek.enabled
                implicitWidth: 4
                implicitHeight: 12
                radius: 2
                color: seek.visualPosition > 0.06 ? Design.Theme.ink : Design.Theme.text
            }
        }

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Design.Metrics.gapLoose
            visible: root.player !== null

            Design.IconButton {
                objectName: "mediaPrevious"
                anchors.verticalCenter: parent.verticalCenter
                iconName: "previous"
                text: qsTr("Previous")
                enabled: root._controllable && root.player.canGoPrevious
                onClicked: {
                    root._keepPlayer();
                    root.player.previous();
                }
            }

            // The button is a circle while the track plays, and a rounded square
            // while it is paused.
            T.AbstractButton {
                id: play

                objectName: "mediaPlay"
                width: 44
                height: 44
                scale: down ? Design.Metrics.pressScale : 1
                text: root.playing ? qsTr("Pause") : qsTr("Play")
                enabled: root._controllable && (root.playing ? root.player.canPause : root.player.canPlay)
                opacity: enabled ? 1 : Design.Theme.disabled
                onClicked: {
                    root._keepPlayer();
                    root.player.togglePlaying();
                }

                Accessible.role: Accessible.Button
                Accessible.name: text

                Behavior on scale {
                    Design.SnapSpring {
                        epsilon: 0.002
                    }
                }

                contentItem: Item {
                    Design.Icon {
                        anchors.centerIn: parent
                        name: root.playing ? "pause" : "play"
                        color: Design.Theme.ink
                    }
                }

                background: Rectangle {
                    radius: root.playing ? play.height / 2 : Design.Metrics.radiusCard
                    color: Design.Theme.accent

                    Behavior on radius {
                        Design.FlowSpring {}
                    }

                    Rectangle {
                        anchors.fill: parent
                        radius: parent.radius
                        color: play.enabled && play.hovered ? Design.Theme.hover : "transparent"

                        Behavior on color {
                            Design.Tint {}
                        }
                    }

                    Design.FocusRing {
                        target: play
                        around: parent.radius
                    }
                }
            }

            Design.IconButton {
                objectName: "mediaNext"
                anchors.verticalCenter: parent.verticalCenter
                iconName: "next"
                text: qsTr("Next")
                enabled: root._controllable && root.player.canGoNext
                onClicked: {
                    root._keepPlayer();
                    root.player.next();
                }
            }
        }

        // No player. A dim icon is the full content.
        Item {
            objectName: "mediaEmpty"
            width: root._inner
            height: Design.Metrics.rowHeight
            visible: root.player === null
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("Nothing is playing")

            Design.Icon {
                anchors.centerIn: parent
                name: "music"
                size: Design.Metrics.iconLarge
                color: Design.Theme.muted
                opacity: 0.5
            }
        }
    }
}
