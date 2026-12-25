// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The media panel: the transport and the position of the player, the selector
// for more than one player, and the empty panel. The players are fakes with
// the properties of MprisPlayer.

import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Design as Design
import Phosphor.Theme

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

    // The host selects the current player. test_current_player has its rule.
    Component {
        id: hostComponent

        QtObject {
            property var list: []
            readonly property int playerCount: list.length
            property QtObject currentPlayer: null

            function playerAt(index: int): var {
                return list[index];
            }
        }
    }

    function panel(players: var): var {
        const item = createTemporaryObject(panelComponent, testCase, {
            "mpris": createTemporaryObject(hostComponent, testCase, {
                "list": players,
                "currentPlayer": players.find(item => item.isPlaying) ?? players[0] ?? null
            })
        });
        verify(item);
        waitForRendering(item);
        return item;
    }

    function cleanup() {
        AppearanceStore.setValue("visualizer", "bars");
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

    function test_the_transport_shows_the_pointer_data() {
        return [
            {
                "tag": "play",
                "name": "mediaPlay"
            },
            {
                "tag": "position",
                "name": "mediaPosition"
            }
        ];
    }

    function test_the_transport_shows_the_pointer(data) {
        const one = player();
        const item = panel([one]);
        const control = findChild(item, data.name);
        control.hoverEnabled = true;
        // The place is not on the mark of the button or on the handle of the slider.
        const x = control.width * 0.8;
        const y = control.height / 2;
        const color = () => {
            const at = control.mapToItem(item, x, y);
            wait(400);
            return grabImage(item).pixel(at.x, at.y);
        };
        mouseMove(testCase, 1, testCase.height - 1);
        const rest = color();
        mouseMove(control, x, y);
        verify(control.hovered);
        verify(!Qt.colorEqual(color(), rest));

        one.canControl = false;
        verify(!control.enabled);
        const off = color();
        mouseMove(testCase, 1, testCase.height - 1);
        verify(Qt.colorEqual(color(), off));
    }

    function test_the_visualizer_and_the_appearance_button_show_the_pointer() {
        const item = panel([player()]);
        const button = createTemporaryObject(appearanceComponent, testCase);
        for (const [control, name] of [[findChild(item, "mediaVisualizer"), "mediaVisualizerHover"], [button, "appearanceHover"]]) {
            const cover = findChild(control, name);
            control.hoverEnabled = true;
            mouseMove(testCase, 1, testCase.height - 1);
            tryVerify(() => cover.color.a === 0);
            mouseMove(control, control.width / 2, control.height / 2);
            tryVerify(() => Qt.colorEqual(cover.color, Design.Theme.hover));
        }
    }

    Component {
        id: appearanceComponent
        AppearanceButton {
            anchors.right: parent.right
            anchors.bottom: parent.bottom
        }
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
        // Back to the old position, which the player still reports.
        keyClick(Qt.Key_Left);
        compare(one.calls, [35, 30]);
    }

    function test_a_screen_reader_seeks() {
        const one = player();
        const item = panel([one]);
        const slider = findChild(item, "mediaPosition");
        verify(screenReader.increase(slider));
        compare(one.calls, [35]);
        compare(slider.value, 35);
        verify(screenReader.decrease(slider));
        compare(one.calls, [35, 30]);
        verify(screenReader.setValue(slider, 60));
        compare(one.calls, [35, 30, 60]);
        compare(slider.value, 60);
        slider.value = 120;
        slider.increase();
        compare(one.calls, [35, 30, 60, 120], "no call at the end of the track");
    }

    // A press changes the style: from the pointer or a screen reader.
    function test_the_visualizer_changes_its_style() {
        const item = panel([player()]);
        const picture = findChild(item, "mediaVisualizer");
        AppearanceStore.setValue("visualizer", "bars");
        compare(picture.Accessible.role, Accessible.Button);
        compare(picture.Accessible.description, "Bars");
        verify(screenReader.press(picture));
        compare(Appearance.visualizer, "ribbon");
        compare(picture.Accessible.description, "Ribbon");
        mouseClick(picture);
        compare(Appearance.visualizer, "halo");
        mouseClick(picture);
        compare(Appearance.visualizer, "bars");
    }

    function test_the_player_gets_no_call_for_its_own_changes() {
        const one = player();
        const item = panel([one]);
        const slider = findChild(item, "mediaPosition");
        one.position = 100;
        one.length = 80;
        compare(slider.value, 80);
        one.length = 200;
        compare(slider.value, 100);
        one.canSeek = false;
        slider.increase();
        compare(one.calls, []);
        compare(slider.value, 100, "a disabled slider keeps the position");
    }

    function test_a_position_after_the_end_sends_nothing() {
        const one = player({
            "position": 100,
            "length": 80
        });
        const slider = findChild(panel([one]), "mediaPosition");
        compare(slider.value, 80);
        slider.forceActiveFocus();
        keyClick(Qt.Key_Right);
        compare(one.calls, []);
    }

    function test_a_drag_ends_with_its_player_data() {
        return [
            {
                "tag": "the player cannot seek any more",
                "act": (item, one, two) => one.canSeek = false,
                "expected": 30
            },
            {
                "tag": "another player shows",
                "act": (item, one, two) => item.mpris.currentPlayer = two,
                "expected": 10
            }
        ];
    }

    function test_a_drag_ends_with_its_player(data) {
        const one = player();
        const two = player({
            "position": 10
        });
        const item = panel([one, two]);
        item.mpris.currentPlayer = one;
        const slider = findChild(item, "mediaPosition");
        mousePress(slider, slider.width / 2, slider.height / 2);
        mouseMove(slider, slider.width * 0.75, slider.height / 2);
        verify(slider.pressed && slider.value > 80);
        data.act(item, one, two);
        mouseRelease(slider, slider.width * 0.75, slider.height / 2);
        compare(one.calls, []);
        compare(two.calls, []);
        compare(slider.value, data.expected);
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
        compare(item.mpris.currentPlayer, one);
        // The selected player goes away.
        item.mpris.currentPlayer = two;
        item.mpris.list = [two];
        compare(selector.value, 0);
        compare(findChild(item, "mediaTitle").text, "Second");
        verify(!selector.visible);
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
        item.mpris.currentPlayer = two;
        compare(slider.to, 300);
        compare(slider.value, 200);
        compare(slider.Accessible.description, "3:20 of 5:00");
    }

    function test_the_last_player_goes_away() {
        failOnWarning(/TypeError/);
        const item = panel([player()]);
        verify(!findChild(item, "mediaEmpty").visible);
        item.mpris.currentPlayer = null;
        item.mpris.list = [];
        verify(findChild(item, "mediaEmpty").visible);
    }

    function test_no_player_shows_the_dim_icon() {
        const item = panel([]);
        verify(findChild(item, "mediaEmpty").visible);
        verify(!findChild(item, "mediaPlay").visible);
        verify(!findChild(item, "mediaPosition").visible);
        verify(item.implicitHeight < 80, "the height is " + item.implicitHeight);
    }
}
