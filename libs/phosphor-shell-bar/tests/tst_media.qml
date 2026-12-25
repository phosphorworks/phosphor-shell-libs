// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Shell
import Phosphor.Theme

TestCase {
    id: testCase

    name: "BarMedia"
    visible: true
    when: windowShown

    Component {
        id: mediaComp

        Media {}
    }
    // BAR-10: the track is in the name, and an ampersand makes no shortcut.
    function test_theNameHasTheTrack() {
        const media = createTemporaryObject(mediaComp, testCase, {
            "trackArtist": "Tycho",
            "trackTitle": "Rhythm & Woods"
        });
        const button = findChild(media, "mediaButton");
        compare(button.Accessible.name, "Media, Paused: Tycho \u00b7 Rhythm & Woods");
        compare(button.text, "Media");
    }

    Component {
        id: hostComp

        QtObject {
            property QtObject currentPlayer: null
        }
    }
    Component {
        id: playerComp

        QtObject {
            property string trackTitle
            property string trackArtist: "Tycho"
            property string trackArtUrl
            property bool isPlaying: true
            property int playbackState: 1
        }
    }

    // The widget shows the player that the media panel shows.
    function test_theWidgetFollowsTheCurrentPlayer() {
        const first = createTemporaryObject(playerComp, testCase, {
            "trackTitle": "Awake"
        });
        const second = createTemporaryObject(playerComp, testCase, {
            "trackTitle": "Epoch",
            "isPlaying": false,
            "playbackState": 2
        });
        const host = createTemporaryObject(hostComp, testCase);
        const media = createTemporaryObject(mediaComp, testCase, {
            "mpris": host
        });
        const button = findChild(media, "mediaButton");
        verify(!media.available);
        host.currentPlayer = first;
        verify(media.available);
        compare(button.Accessible.name, "Media, Playing: Tycho \u00b7 Awake");
        host.currentPlayer = second;
        compare(button.Accessible.name, "Media, Paused: Tycho \u00b7 Epoch");
        host.currentPlayer = null;
        verify(!media.available);
    }

    SignalSpy {
        id: activatedSpy

        signalName: "activated"
    }

    // BAR-12: the chip opens the media panel, so its name and its press action
    // tell and do the same. Its name was Play or Pause before, and the press
    // action of a screen reader toggled the player.
    function test_thePressActionOpensThePanel() {
        const media = createTemporaryObject(mediaComp, testCase);
        verify(media);
        const button = findChild(media, "mediaButton");
        verify(button);
        compare(button.Accessible.name, "Media");
        activatedSpy.target = media;
        activatedSpy.clear();
        // The press action of a screen reader clicks a button.
        button.click();
        compare(activatedSpy.count, 1);
        // BAR-10: the artwork and a small visualizer, with no text of the track.
        verify(button.implicitWidth < 110);
    }

    Component {
        id: spectrumComp

        QtObject {
            property var samples: []
            property bool capturing: false

            function setActive(owner, enabled) {
                capturing = enabled;
            }
        }
    }

    // The bars show the sound. Without sound they are low, and the capture stops with the track.
    function test_theBarsShowTheSound() {
        const spectrum = createTemporaryObject(spectrumComp, testCase);
        const media = createTemporaryObject(mediaComp, testCase, {
            "available": true,
            "isPlaying": true,
            "spectrum": spectrum,
            "screenName": "DP-1",
            "fullscreenOutputs": []
        });
        const bars = findChild(media, "mediaSpectrum");
        tryCompare(spectrum, "capturing", true);
        verify(bars.shown.some(level => level > 0.2), "a track that plays has bars before the first sample");
        spectrum.samples = [0, 0, 0];
        verify(bars.shown.every(level => level === 0), "the sound is silent");
        spectrum.samples = [0.2, 0.9, 0.4];
        verify(bars.shown.some(level => level > 0.8));
        media.isPlaying = false;
        compare(spectrum.capturing, false);
        spectrum.samples = [];
        verify(bars.shown.every(level => level === 0), "a paused track is a low row");
        media.isPlaying = true;
        tryCompare(spectrum, "capturing", true);
        media.fullscreenOutputs = ["DP-2"];
        compare(spectrum.capturing, true, "the window is on the other screen");
        media.fullscreenOutputs = ["DP-1"];
        compare(spectrum.capturing, false, "a window covers the bar");
        // The signal of the item itself does not run behind the window.
        spectrum.samples = [];
        const phase = bars.phase;
        wait(150);
        compare(bars.phase, phase);
        // Another bar can keep the capture on.
        const still = Array.from(bars.shown);
        spectrum.samples = [0.9, 0.1, 0.9];
        compare(Array.from(bars.shown), still);
        media.raised = true;
        compare(spectrum.capturing, true, "an open drawer brings the bar over the window");
        media.raised = false;
        compare(spectrum.capturing, false);
        media.fullscreenOutputs = [];
        compare(spectrum.capturing, true);
        Motion.reducedMotion = true;
        const captures = spectrum.capturing;
        Motion.reducedMotion = false;
        compare(captures, false, "no capture without motion");
        compare(spectrum.capturing, true);
        media.maximumWidth = media.minimumWidth;
        tryCompare(spectrum, "capturing", false);
    }

    Component {
        id: liveComp

        QtObject {
            property bool overviewActive: false
            property bool fullscreenOutputsKnown: true
            property var fullscreenOutputs: ["DP-1"]
        }
    }

    // The compositor knows which windows cover a bar, and the overview shows the bar over them.
    function test_theCompositorTellsWhatCoversTheBar() {
        const live = createTemporaryObject(liveComp, testCase);
        const media = createTemporaryObject(mediaComp, testCase, {
            "live": live
        });
        compare(media.fullscreenOutputs, ["DP-1"]);
        live.overviewActive = true;
        compare(media.fullscreenOutputs, []);
        live.overviewActive = false;
        live.fullscreenOutputsKnown = false;
        compare(media.fullscreenOutputs, Toplevels.fullscreenOutputs);
    }

    // The bars go before the whole chip folds.
    function test_theChipShrinksToTheArtwork() {
        const media = createTemporaryObject(mediaComp, testCase, {
            "available": true
        });
        const full = media.implicitWidth;
        compare(media.minimumWidth, 40);
        verify(full > 90, full);
        media.maximumWidth = full;
        waitForRendering(media);
        compare(media.implicitWidth, full, "the chip fits in its own width");
        media.maximumWidth = full - 1;
        tryCompare(media, "implicitWidth", media.minimumWidth);
        verify(!findChild(media, "mediaSpectrum").visible);
        media.available = false;
        compare(media.minimumWidth, 0);
    }
}
