// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The media panel: the transport and the position of the player, the selector
// for more than one player, and the empty panel. The players are fakes with
// the properties of MprisPlayer.

import QtQuick
import QtTest
import Phosphor.Bar

TestCase {
    id: testCase

    name: "MediaPanel"
    when: windowShown
    width: 400
    height: 500
    visible: true

    Component {
        id: playerComponent

        QtObject {
            property string identity: "Player"
            property string trackTitle: "Title"
            property string trackArtist: "Artist"
            property string trackArtUrl
            property bool isPlaying: false
            property bool canControl: true
            property bool canPlay: true
            property bool canPause: true
            property bool canSeek: true
            property bool canGoNext: true
            property bool canGoPrevious: true
            property real position: 30
            property real length: 120
            property var calls: []

            function togglePlaying(): void {
                calls.push("toggle");
            }
            function next(): void {
                calls.push("next");
            }
            function previous(): void {
                calls.push("previous");
            }
            function setPosition(seconds: real): void {
                calls.push(Math.round(seconds));
            }
        }
    }

    Component {
        id: panelComponent

        MediaPanel {
            inDrawer: true
            width: implicitWidth
            height: implicitHeight
            spectrum: null
        }
    }

    function player(values: var): var {
        return createTemporaryObject(playerComponent, testCase, values ?? {});
    }

    function panel(players: var): var {
        const item = createTemporaryObject(panelComponent, testCase, {
            "players": players
        });
        verify(item);
        waitForRendering(item);
        return item;
    }

    function init() {
        failOnWarning(/Binding loop detected/);
    }

    function test_transport_calls_the_player() {
        const one = player();
        const item = panel([one]);
        mouseClick(findChild(item, "mediaPrevious"));
        mouseClick(findChild(item, "mediaPlay"));
        mouseClick(findChild(item, "mediaNext"));
        compare(one.calls, ["previous", "toggle", "next"]);
    }

    function test_transport_follows_the_capabilities() {
        const item = panel([player({
                "canGoNext": false,
                "canGoPrevious": false,
                "canSeek": false,
                "canPlay": false
            })]);
        verify(!findChild(item, "mediaPrevious").enabled);
        verify(!findChild(item, "mediaNext").enabled);
        verify(!findChild(item, "mediaPlay").enabled);
        verify(!findChild(item, "mediaPosition").enabled);
    }

    function test_the_slider_shows_the_position_and_seeks() {
        const one = player();
        const item = panel([one]);
        const slider = findChild(item, "mediaPosition");
        compare(slider.value, 30);
        one.position = 60;
        compare(slider.value, 60);
        mousePress(slider, slider.width / 2, slider.height / 2);
        mouseMove(slider, slider.width * 0.75, slider.height / 2);
        // The player does not move the slider while the user drags it.
        one.position = 61;
        verify(Math.abs(slider.value - 90) < 3, "the value is " + slider.value);
        compare(one.calls.length, 0);
        mouseRelease(slider, slider.width * 0.75, slider.height / 2);
        compare(one.calls.length, 1);
        verify(Math.abs(one.calls[0] - 90) < 3, "the call is " + one.calls[0]);
        // The slider stays there until the player reports the new position.
        verify(Math.abs(slider.value - 90) < 3, "the value is " + slider.value);
    }

    function test_arrow_keys_seek() {
        const one = player();
        const item = panel([one]);
        const slider = findChild(item, "mediaPosition");
        slider.forceActiveFocus();
        keyClick(Qt.Key_Right);
        compare(one.calls, [35]);
    }

    function test_a_stream_has_no_position() {
        verify(!findChild(panel([player({
                "length": 0
            })]), "mediaPosition").visible);
    }

    function test_one_player_shows_no_selector() {
        verify(!findChild(panel([player()]), "mediaPlayers").visible);
    }

    function test_the_selector_changes_the_player() {
        const one = player({
            "identity": "One",
            "trackTitle": "First"
        });
        const two = player({
            "identity": "Two",
            "trackTitle": "Second",
            "isPlaying": true
        });
        const item = panel([one, two]);
        const selector = findChild(item, "mediaPlayers");
        verify(selector.visible);
        compare(selector.options.map(option => option.text), ["One", "Two"]);
        // The player that plays shows first.
        compare(findChild(item, "mediaTitle").text, "Second");
        compare(selector.value, 1);
        mouseClick(selector, 12, selector.height / 2);
        compare(findChild(item, "mediaTitle").text, "First");
        mouseClick(findChild(item, "mediaNext"));
        compare(one.calls, ["next"]);
        compare(two.calls, []);
        // The panel falls back when the selected player goes away.
        item.players = [two];
        compare(findChild(item, "mediaTitle").text, "Second");
        verify(!selector.visible);
    }

    function test_a_pause_keeps_the_player() {
        const one = player({
            "trackTitle": "First"
        });
        const two = player({
            "trackTitle": "Second",
            "isPlaying": true
        });
        const item = panel([one, two]);
        mouseClick(findChild(item, "mediaPlay"));
        two.isPlaying = false;
        compare(findChild(item, "mediaTitle").text, "Second");
        mouseClick(findChild(item, "mediaPlay"));
        compare(two.calls, ["toggle", "toggle"]);
        compare(one.calls, []);
    }

    function test_a_longer_player_shows_its_position() {
        const one = player({
            "isPlaying": true
        });
        const two = player({
            "position": 200,
            "length": 300
        });
        const item = panel([one, two]);
        const slider = findChild(item, "mediaPosition");
        compare(slider.value, 30);
        compare(slider.Accessible.description, "0:30 of 2:00");
        item.selectedPlayer = two;
        compare(slider.to, 300);
        compare(slider.value, 200);
        compare(slider.Accessible.description, "3:20 of 5:00");
    }

    function test_no_player_shows_the_dim_icon() {
        const item = panel([]);
        verify(findChild(item, "mediaEmpty").visible);
        verify(!findChild(item, "mediaPlay").visible);
        verify(!findChild(item, "mediaPosition").visible);
        verify(item.implicitHeight < 80, "the height is " + item.implicitHeight);
    }
}
