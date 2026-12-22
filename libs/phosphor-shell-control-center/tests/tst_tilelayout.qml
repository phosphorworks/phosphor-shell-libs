// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Controls keep their natural height in a single-column surface.

import QtQuick
import QtQuick.Layouts
import QtTest
import Phosphor.ControlCenter
import Phosphor.Theme
import "../../../tests/qml/FocusChecks.js" as FocusChecks

TestCase {
    id: testCase

    name: "TileLayout"
    when: windowShown
    visible: true
    width: 400
    height: 400

    Component {
        id: controlCenterComp

        ControlCenter {}
    }

    Component {
        id: toggleComp

        Tile {}
    }

    Component {
        id: sliderComp

        SliderTile {}
    }

    Component {
        id: detailComp

        Item {
            implicitHeight: 100
        }
    }

    // Tiles with a detail view, for the return of the focus.
    QtObject {
        id: detailProvider

        function createTile(id, parent) {
            return toggleComp.createObject(parent, {
                objectName: id,
                label: id,
                detailContent: detailComp
            });
        }
    }

    QtObject {
        id: provider

        function createTile(id, parent) {
            if (id === "slider")
                return sliderComp.createObject(parent, {
                    objectName: id
                });
            return toggleComp.createObject(parent, {
                objectName: id
            });
        }
    }

    // Tab shows the ring of the tile and of its details button. A click
    // shows neither, because a tap gives no focus.
    function test_theTileShowsItsRingForTheKeyboardOnly() {
        const tile = createTemporaryObject(toggleComp, testCase, {
            width: 320,
            label: "Wi-Fi",
            detailPanelId: "network"
        });
        waitForRendering(tile);
        const ring = findChild(tile, "tile-focus-ring");
        const chevronRing = findChild(tile, "tile-chevron-focus-ring");
        verify(ring !== null && chevronRing !== null);
        mouseClick(tile, 40, tile.height / 2);
        verify(!tile.activeFocus, "a click gives the tile no focus");
        verify(!ring.visible);
        tile.forceActiveFocus(Qt.TabFocusReason);
        verify(ring.visible, "Tab shows the ring of the tile");
        verify(ring.x < 0, "the ring is outside the tile");
        verify(!chevronRing.visible);
        keyClick(Qt.Key_Tab);
        verify(chevronRing.visible, "Tab shows the ring of the details button");
        verify(!ring.visible);
    }
    // A detail view that a tap opened gives no focus back, so no ring shows.
    // One that the keyboard opened gives the focus back with its ring.
    function test_theFocusComesBackWithItsRingForTheKeyboardOnly() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            provider: detailProvider,
            tileIds: ["network"],
            width: 400,
            height: 400
        });
        const tile = findChild(cc, "network");
        verify(tile && tile.hasDetail);
        waitForRendering(cc);
        const ring = findChild(tile, "tile-focus-ring");
        const chevronRing = findChild(tile, "tile-chevron-focus-ring");
        mouseClick(tile, tile.width - 22, tile.height / 2);
        compare(cc.detailTileId, "network", "a tap on the chevron opens the detail view");
        cc.closeDetail();
        verify(!ring.visible && !chevronRing.visible, "no ring after a tap");
        verify(!tile.activeFocus);
        tile.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Tab);
        verify(chevronRing.visible);
        keyClick(Qt.Key_Space);
        compare(cc.detailTileId, "network", "the keyboard opens the detail view");
        cc.closeDetail();
        verify(chevronRing.visible, "the focus comes back to the details button, with its ring");
    }

    // The clip of the tiles leaves the whole ring of a tile at an edge, and
    // the tiles keep their places.
    function test_aTileAtTheEdgeShowsItsWholeRing() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            provider: provider,
            tileIds: ["first", "second", "third"],
            width: 400,
            height: 400
        });
        waitForRendering(cc);
        const scroller = findChild(cc, "control-center-scroller");
        for (const id of ["first", "second", "third"]) {
            const tile = findChild(cc, id);
            tile.forceActiveFocus(Qt.TabFocusReason);
            const ring = findChild(tile, "tile-focus-ring");
            verify(ring.visible);
            verify(FocusChecks.ringInside(ring, scroller), "the ring of " + id + " is inside the clip");
        }
        const first = findChild(cc, "first").mapToItem(cc, 0, 0);
        fuzzyCompare(first.x, Appearance.padding + 1, 0.5);
    }

    // The slider and the details button are the Tab stops of a slider tile,
    // each with its ring. The tile itself is no Tab stop with no ring.
    function test_theSliderTileHasTwoTabStopsWithRings() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            detailContent: detailComp
        });
        waitForRendering(tile);
        verify(!tile.activeFocusOnTab, "the tile is no Tab stop of its own");
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        slider.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        compare(moves.length, 1);
        fuzzyCompare(moves[0], 5, 0.01);
        keyClick(Qt.Key_Tab);
        const details = findChild(tile, "sliderTileDetails");
        verify(details.visualFocus, "Tab reaches the details button");
        verify(findChild(tile, "slider-tile-details-focus-ring").visible);
        compare(tile.keyboardFocusItem, details);
    }

    function test_theSliderTileKnobHasARing() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 90
        });
        FocusChecks.knobHasARing(testCase, findChild(tile, "sliderTileSlider"));
    }

    // The focus ring of a control, under the control.
    function ringOf(control) {
        const rings = FocusChecks.itemsUnder(control, node => node !== control && node.control === control && node.border !== undefined);
        verify(rings.length === 1, "the control has one focus ring");
        return rings[0];
    }

    // The header buttons sit at the top of the tiles. Their rings show whole
    // in the clip, and the header keeps its place.
    function test_theHeaderButtonsShowTheirWholeRings() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            batteryAvailable: true,
            provider: provider,
            tileIds: ["first"],
            width: 400,
            height: 400
        });
        waitForRendering(cc);
        const scroller = findChild(cc, "control-center-scroller");
        for (const name of ["quickSettingsBattery", "quickSettingsClose"]) {
            const button = findChild(cc, name);
            verify(button, name);
            button.forceActiveFocus(Qt.TabFocusReason);
            const ring = ringOf(button);
            verify(ring.visible, "Tab shows the ring of " + name);
            verify(FocusChecks.ringInside(ring, scroller), "the ring of " + name + " is inside the clip");
        }
        const header = findChild(cc, "control-center-main").mapToItem(cc, 0, 0);
        fuzzyCompare(header.x, Appearance.padding + 1, 0.5);
        fuzzyCompare(header.y, Appearance.padding + 1, 0.5);
    }

    // The mute button of a slider tile is a Tab stop with a ring. Tab goes
    // from the mute button to the slider and then to the details button,
    // and each stop shows its ring.
    function test_eachTabStopOfASliderTileShowsARing() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 110,
            hasIconAction: true,
            detailContent: detailComp
        });
        waitForRendering(tile);
        const mute = findChild(tile, "sliderTileMute");
        verify(mute, "the mute button");
        const slider = findChild(tile, "sliderTileSlider");
        const details = findChild(tile, "sliderTileDetails");
        mute.forceActiveFocus(Qt.TabFocusReason);
        for (const stop of [mute, slider, details]) {
            verify(stop.visualFocus, stop.objectName + " has the keyboard focus");
            verify(ringOf(stop).visible, "the ring of " + stop.objectName);
            compare(tile.keyboardFocusItem, stop);
            keyClick(Qt.Key_Tab);
        }
    }

    // The tile is a group for a screen reader, not a second slider. The
    // slider gives the readout.
    function test_theSliderTileIsOneSliderForAScreenReader() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 90,
            label: "Volume",
            value: 40
        });
        verify(tile.Accessible.role !== Accessible.Slider, "the tile is not a slider");
        compare(tile.Accessible.role, Accessible.Grouping);
        compare(findChild(tile, "sliderTileSlider").Accessible.description, "40%");
    }

    Component {
        id: servicePanelComp

        FocusScope {
            property bool embedded: false
            property real railT: 0
            property int backReason: Qt.OtherFocusReason
            signal backRequested
            signal closeRequested
            signal panelRequested(string panelId)
            implicitHeight: 200
        }
    }

    // A pointer close of a detail view that the keyboard opened gives the
    // focus back with no ring. Escape or a key on the back button gives it
    // back with its ring.
    function test_aPointerCloseGivesTheFocusBackWithNoRing() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            provider: detailProvider,
            tileIds: ["network"],
            width: 400,
            height: 400
        });
        const tile = findChild(cc, "network");
        waitForRendering(cc);
        const chevronRing = findChild(tile, "tile-chevron-focus-ring");
        const detail = FocusChecks.itemsUnder(cc, node => node.dismissed !== undefined && node.tileId !== undefined)[0];
        verify(detail, "the detail panel");
        // The body of the tile: the focus of the tile goes back to the part
        // that had it last.
        const body = findChild(tile, "tile-focus-ring").control;
        const openByKey = () => {
            body.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Tab);
            verify(chevronRing.visible);
            keyClick(Qt.Key_Space);
            compare(cc.detailTileId, "network");
            tryVerify(() => detail.activeFocus);
        };
        openByKey();
        const back = findChild(detail, "detailPanelBack");
        verify(back, "the back button");
        mouseClick(back);
        compare(cc.detailTileId, "", "a click on the back button closes the detail view");
        verify(!chevronRing.visible, "no ring after a pointer close");
        openByKey();
        keyClick(Qt.Key_Escape);
        compare(cc.detailTileId, "");
        verify(chevronRing.visible, "Escape gives the focus back with its ring");
        openByKey();
        back.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        compare(cc.detailTileId, "");
        verify(chevronRing.visible, "a key on the back button gives the focus back with its ring");
    }

    // The same for a service page: the page gives the reason of its back
    // request.
    function test_aPointerCloseOfAServicePageGivesNoRing() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            batteryAvailable: true,
            provider: provider,
            tileIds: ["first"],
            width: 400,
            height: 400,
            detailPanels: {
                battery: servicePanelComp
            }
        });
        waitForRendering(cc);
        const battery = findChild(cc, "quickSettingsBattery");
        const ring = ringOf(battery);
        const loader = findChild(cc, "quickDetailLoader");
        const first = findChild(cc, "first");
        const openByKey = () => {
            // A control that has the focus keeps its reason: move the focus
            // away first.
            first.forceActiveFocus(Qt.TabFocusReason);
            battery.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Space);
            compare(cc.detailPanelId, "battery");
            verify(loader.item);
        };
        openByKey();
        loader.item.backReason = Qt.OtherFocusReason;
        loader.item.backRequested();
        compare(cc.detailPanelId, "");
        verify(battery.activeFocus, "the focus comes back to the battery button");
        verify(!ring.visible, "no ring after a pointer close");
        openByKey();
        loader.item.backReason = Qt.TabFocusReason;
        loader.item.backRequested();
        compare(cc.detailPanelId, "");
        verify(ring.visible, "a key gives the focus back with its ring");
    }

    // A tap on a tile with no keyboard part keeps the place of the keyboard:
    // the focus goes back to the control that had it, with its own reason.
    function test_aTapKeepsThePlaceOfTheKeyboard() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            provider: detailProvider,
            tileIds: ["network"],
            width: 400,
            height: 400
        });
        const tile = findChild(cc, "network");
        waitForRendering(cc);
        const nightLight = findChild(cc, "quickSettings-nightlight");
        const ring = ringOf(nightLight);
        nightLight.forceActiveFocus(Qt.TabFocusReason);
        verify(ring.visible);
        mouseClick(tile, tile.width - 22, tile.height / 2);
        compare(cc.detailTileId, "network", "a tap on the chevron opens the detail view");
        cc.closeDetail();
        verify(nightLight.activeFocus, "the focus comes back to the control of the keyboard");
        verify(ring.visible, "with its ring");
        // A control that has the focus keeps its reason: move the focus away
        // first.
        tile.forceActiveFocus(Qt.TabFocusReason);
        nightLight.forceActiveFocus(Qt.MouseFocusReason);
        verify(!ring.visible);
        mouseClick(tile, tile.width - 22, tile.height / 2);
        compare(cc.detailTileId, "network");
        cc.closeDetail();
        verify(nightLight.activeFocus, "the focus comes back after a click too");
        verify(!ring.visible, "with no ring");
    }

    // The detail panel of a control center, found by its signals.
    function detailPanelOf(cc) {
        const panels = FocusChecks.itemsUnder(cc, node => node.dismissed !== undefined && node.tileId !== undefined);
        verify(panels.length === 1, "the detail panel");
        return panels[0];
    }

    // The keyboard opens a detail view from a details button, and a click on
    // the back button closes it. The focus goes back to the details button
    // with no ring, so the next Tab goes on from there.
    function test_aPointerCloseKeepsThePlaceOfTheDetailsButton() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            provider: detailProvider,
            tileIds: ["network"],
            width: 400,
            height: 400
        });
        const tile = findChild(cc, "network");
        waitForRendering(cc);
        const chevronRing = findChild(tile, "tile-chevron-focus-ring");
        const chevron = chevronRing.control;
        const after = chevron.nextItemInFocusChain(true);
        verify(after && after !== chevron);
        const detail = detailPanelOf(cc);
        chevron.forceActiveFocus(Qt.TabFocusReason);
        verify(chevronRing.visible);
        keyClick(Qt.Key_Space);
        compare(cc.detailTileId, "network");
        tryVerify(() => detail.activeFocus);
        mouseClick(findChild(detail, "detailPanelBack"));
        compare(cc.detailTileId, "");
        verify(chevron.activeFocus, "the focus comes back to the details button");
        verify(!chevronRing.visible, "with no ring after a click");
        keyClick(Qt.Key_Tab);
        verify(after.activeFocus, "the next Tab goes on from the details button");
    }

    // Tile A has the keyboard focus, and a tap opens the detail view of tile
    // B. A click closes it. The focus goes back to tile A with no ring, so
    // the next Tab goes on from tile A.
    function test_aTapOnAnotherTileKeepsThePlaceOfTheKeyboard() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            provider: detailProvider,
            tileIds: ["a", "b"],
            width: 400,
            height: 400
        });
        waitForRendering(cc);
        const tileA = findChild(cc, "a");
        const tileB = findChild(cc, "b");
        const ringA = findChild(tileA, "tile-focus-ring");
        const focusA = ringA.control;
        const after = focusA.nextItemInFocusChain(true);
        verify(after && after !== focusA);
        focusA.forceActiveFocus(Qt.TabFocusReason);
        verify(ringA.visible);
        mouseClick(tileB, tileB.width - 22, tileB.height / 2);
        compare(cc.detailTileId, "b", "a tap on the details button of tile B opens its detail view");
        const detail = detailPanelOf(cc);
        tryVerify(() => detail.activeFocus);
        mouseClick(findChild(detail, "detailPanelBack"));
        compare(cc.detailTileId, "");
        verify(focusA.activeFocus, "the focus comes back to tile A");
        verify(!ringA.visible, "with no ring after a click");
        keyClick(Qt.Key_Tab);
        verify(after.activeFocus, "the next Tab goes on from tile A");
    }

    // A drag on the slider of a slider tile gives any value. Only the arrow
    // keys step, by a twentieth of the range, and they follow the layout
    // direction.
    function test_aDragOnTheSliderIsFreeAndTheKeysStep() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            value: 50
        });
        waitForRendering(tile);
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        const y = slider.height / 2;
        // 37.3 % of the groove, past the half width of the knob.
        const x = slider.handle.width / 2 + 0.373 * (slider.availableWidth - slider.handle.width);
        mousePress(slider, slider.width / 2, y);
        mouseMove(slider, x + 10, y);
        mouseMove(slider, x, y);
        mouseRelease(slider, x, y);
        verify(moves.length > 0, "the drag moves the level");
        const dragged = moves[moves.length - 1];
        fuzzyCompare(dragged, 37.3, 0.6);
        verify(Math.abs(dragged / 5 - Math.round(dragged / 5)) > 0.01, "the drag gives " + dragged + ", not a step of the keys");
        moves.length = 0;
        // The host has not echoed the drag yet: the keys step from the
        // value of the drag, not from the old value.
        slider.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Left);
        compare(moves.length, 2);
        fuzzyCompare(moves[0], dragged + 5, 0.001);
        fuzzyCompare(moves[1], dragged, 0.001);
    }

    // A host that echoes late: each step adds to the last value that the
    // tile sent, so the level does not stall.
    function test_theStepsAddUpWhileTheHostIsLate() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            value: 50
        });
        waitForRendering(tile);
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        slider.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Right);
        compare(moves, [55, 60]);
        // The echo of the first step comes. The second step is still on
        // its way, so the next step adds to it.
        tile.value = 55;
        keyClick(Qt.Key_Right);
        compare(moves, [55, 60, 65]);
        // Fast presses add up from the same sum. TestCase cannot send the
        // auto-repeat events of a held key, and the tile treats them as presses.
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Right);
        compare(moves, [55, 60, 65, 70, 75]);
    }

    // A host that rounds what it reports, as the audio and brightness tiles
    // do to whole percent, still echoes the values that the tile sent.
    function test_aRoundedEchoKeepsTheSteps() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            value: 50
        });
        waitForRendering(tile);
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        const y = slider.height / 2;
        const x = slider.handle.width / 2 + 0.373 * (slider.availableWidth - slider.handle.width);
        mousePress(slider, slider.width / 2, y);
        mouseMove(slider, x + 10, y);
        mouseMove(slider, x, y);
        mouseRelease(slider, x, y);
        const dragged = moves[moves.length - 1];
        fuzzyCompare(dragged, 37.3, 0.6);
        moves.length = 0;
        slider.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Right);
        // The host echoes the drag, rounded. The two steps are on their way.
        tile.value = Math.round(dragged);
        keyClick(Qt.Key_Right);
        compare(moves.length, 3);
        fuzzyCompare(moves[2], dragged + 15, 0.001);
    }

    // A step that gives no new value sends nothing. While steps are on
    // their way, a step back to the level of the host waits for its echo
    // as any other step does.
    function test_aStepWithNoEchoDoesNotStay() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            value: 50
        });
        waitForRendering(tile);
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        slider.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Left);
        compare(moves, [55, 50]);
        // The echo of the first step comes. The second step is still on its
        // way, so the next step adds to it.
        tile.value = 55;
        keyClick(Qt.Key_Right);
        compare(moves, [55, 50, 55]);
        // At the end of the range, a step sends nothing.
        moves.length = 0;
        tile.value = 100;
        keyClick(Qt.Key_Right);
        compare(moves, []);
        keyClick(Qt.Key_Left);
        compare(moves, [95]);
    }

    // Right, Left and Right before the host echoes: the host echoes each
    // write late, and the level ends at the last value that the user asked
    // for.
    function test_aStepBackWaitsForItsEcho() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            value: 50
        });
        waitForRendering(tile);
        const moves = [];
        const writes = [];
        tile.moved.connect(value => {
            moves.push(value);
            writes.push(value);
        });
        const echo = () => tile.value = writes.shift();
        const slider = findChild(tile, "sliderTileSlider");
        slider.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Left);
        echo();
        keyClick(Qt.Key_Right);
        echo();
        echo();
        compare(moves, [55, 50, 55]);
        compare(tile.value, 55);
        // Each echo came, so the next step adds to the level of the host.
        keyClick(Qt.Key_Right);
        compare(moves, [55, 50, 55, 60]);
    }

    // A host that stores 15 levels, as a backlight can, reports a value up
    // to a half level from the value that the tile sent. The tolerance of
    // the brightness tile covers this, so fast steps still add up.
    function test_aQuantizingHostKeepsTheSteps() {
        const levels = 15;
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            value: 50,
            echoTolerance: 0.5 + 50 / levels
        });
        waitForRendering(tile);
        const moves = [];
        const writes = [];
        tile.moved.connect(value => {
            moves.push(value);
            writes.push(value);
        });
        // The host stores the nearest level and reports whole percent.
        const echo = () => tile.value = Math.round(Math.round(writes.shift() / 100 * levels) / levels * 100);
        const slider = findChild(tile, "sliderTileSlider");
        slider.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Right);
        echo();
        keyClick(Qt.Key_Right);
        echo();
        echo();
        compare(moves, [55, 60, 65]);
        compare(tile.value, 67);
    }

    // A host can report a level past the end of the range, such as a
    // boosted volume. A step up then sends nothing, and a step down starts
    // from the end of the range.
    function test_aStepUpNeverLowersTheLevel() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            value: 120
        });
        waitForRendering(tile);
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        slider.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        slider.Accessible.increaseAction();
        compare(moves, []);
        keyClick(Qt.Key_Left);
        compare(moves, [95]);
    }

    // An echo exactly a half unit away, from a host that stores 32-bit
    // floats, is still an echo.
    function test_anEchoAtTheToleranceIsAnEcho() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            from: 0,
            to: 1,
            value: 0.5
        });
        waitForRendering(tile);
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        slider.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Right);
        tile.value = Math.fround(0.555);
        keyClick(Qt.Key_Right);
        compare(moves.length, 3);
        fuzzyCompare(moves[2], 0.65, 1e-9);
    }

    // A value that the tile did not send replaces the steps on their way:
    // the next step adds to the new value.
    function test_aValueFromTheHostResetsTheSteps() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            value: 50
        });
        waitForRendering(tile);
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        slider.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        tile.value = 20;
        keyClick(Qt.Key_Right);
        compare(moves, [55, 25]);
    }

    // The wheel adds up its steps as the keys do.
    function test_theWheelStepsAddUp() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            value: 50
        });
        waitForRendering(tile);
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        mouseWheel(slider, slider.width / 2, slider.height / 2, 0, 120);
        mouseWheel(slider, slider.width / 2, slider.height / 2, 0, 120);
        compare(moves, [55, 60]);
    }

    // A touchpad or a high-resolution wheel sends small events. They add up
    // to a step per notch of 120 units, and a change of direction starts a
    // new sum.
    function test_smallWheelEventsAddUpToOneStep() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            value: 50
        });
        waitForRendering(tile);
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        for (let i = 0; i < 7; ++i)
            mouseWheel(slider, slider.width / 2, slider.height / 2, 0, 15);
        compare(moves, []);
        mouseWheel(slider, slider.width / 2, slider.height / 2, 0, 15);
        compare(moves, [55]);
        // 60 units up, then 60 down: the sum starts again at the change.
        for (let i = 0; i < 4; ++i)
            mouseWheel(slider, slider.width / 2, slider.height / 2, 0, 15);
        for (let i = 0; i < 4; ++i)
            mouseWheel(slider, slider.width / 2, slider.height / 2, 0, -15);
        compare(moves, [55]);
        for (let i = 0; i < 4; ++i)
            mouseWheel(slider, slider.width / 2, slider.height / 2, 0, -15);
        compare(moves, [55, 50]);
    }

    // The small events of the wheel add up only while they come in one
    // movement. The sum starts again after a pause, and when the tile
    // becomes unavailable.
    function test_theWheelSumStartsAgain() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            value: 50
        });
        waitForRendering(tile);
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        const x = slider.width / 2;
        const y = slider.height / 2;
        mouseWheel(slider, x, y, 0, 60);
        tile.available = false;
        tile.available = true;
        mouseWheel(slider, x, y, 0, 60);
        compare(moves, []);
        mouseWheel(slider, x, y, 0, 60);
        compare(moves, [55]);
        // A pause longer than the gap of the tile.
        mouseWheel(slider, x, y, 0, 60);
        wait(600);
        mouseWheel(slider, x, y, 0, 60);
        compare(moves, [55]);
    }

    // The increase and decrease actions of a screen reader step the slider
    // by a twentieth of the range, as the keys do.
    function test_aScreenReaderStepsTheSlider() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            value: 50
        });
        waitForRendering(tile);
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        slider.Accessible.increaseAction();
        slider.Accessible.increaseAction();
        slider.Accessible.decreaseAction();
        compare(moves, [55, 60, 55]);
    }

    // A screen reader can also set the value through the value interface,
    // which writes the value of the slider. The host hears it. A value from
    // the host sends nothing back.
    function test_aScreenReaderSetsTheValue() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            value: 50
        });
        waitForRendering(tile);
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        tile.value = 60;
        compare(slider.value, 60);
        compare(moves, []);
        // A write from JavaScript removes the binding of the slider to the
        // level, and a write of a screen reader from C++ does not. Only the
        // path from the value to the host is under test, so the binding
        // comes back after the write.
        slider.value = 70;
        slider.value = Qt.binding(() => tile.value);
        compare(moves, [70]);
        // The tile sent 70, so the next step adds to it.
        slider.Accessible.increaseAction();
        compare(moves, [70, 75]);
        tile.value = 75;
        compare(slider.value, 75);
    }

    // An unavailable tile sends no value that a screen reader sets.
    function test_anUnavailableTileSendsNothing() {
        const tile = createTemporaryObject(sliderComp, testCase, {
            width: 220,
            height: 100,
            value: 50,
            available: false
        });
        waitForRendering(tile);
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        // As above, only the path from the value to the host is under test.
        slider.value = 70;
        slider.value = Qt.binding(() => tile.value);
        compare(moves, []);
        slider.Accessible.increaseAction();
        compare(moves, []);
    }

    Component {
        id: mirroredSliderComp

        SliderTile {
            LayoutMirroring.enabled: true
            LayoutMirroring.childrenInherit: true
        }
    }

    // In a right-to-left layout, Right moves the level down.
    function test_theArrowKeysFollowAMirroredLayout() {
        const tile = createTemporaryObject(mirroredSliderComp, testCase, {
            width: 220,
            height: 100,
            value: 50
        });
        waitForRendering(tile);
        const moves = [];
        tile.moved.connect(value => moves.push(value));
        const slider = findChild(tile, "sliderTileSlider");
        verify(slider.mirrored);
        slider.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Left);
        compare(moves, [45, 50]);
        // Increase is a higher value in each layout direction.
        slider.Accessible.increaseAction();
        compare(moves, [45, 50, 55]);
    }

    // The back button of a detail panel shows the keyboard focus as a whole
    // ring outside it. A click shows no ring, and the ripple shows no focus.
    function test_theDetailBackButtonHasARingForTheKeyboardOnly() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            provider: detailProvider,
            tileIds: ["network"],
            width: 400,
            height: 400
        });
        const tile = findChild(cc, "network");
        waitForRendering(cc);
        mouseClick(tile, tile.width - 22, tile.height / 2);
        compare(cc.detailTileId, "network");
        const detail = detailPanelOf(cc);
        tryVerify(() => detail.activeFocus);
        const back = findChild(detail, "detailPanelBack");
        const ring = ringOf(back);
        verify(!ring.visible, "no ring after a tap opens the panel");
        back.forceActiveFocus(Qt.MouseFocusReason);
        verify(back.activeFocus);
        verify(!ring.visible, "no ring for the focus of the pointer");
        // A control that has the focus keeps its reason: move the focus out
        // of the panel first. The panel is a focus scope that would give it
        // straight back to the button.
        testCase.forceActiveFocus();
        verify(!back.activeFocus);
        back.forceActiveFocus(Qt.TabFocusReason);
        verify(ring.visible, "Tab shows the ring");
        verify(ring.x < 0 && ring.y < 0, "the ring is outside the button");
        for (let node = ring.parent; node && node !== cc; node = node.parent) {
            if (node.clip)
                verify(FocusChecks.ringInside(ring, node), "the clip of " + node + " leaves the ring whole");
        }
        verify(FocusChecks.ringInside(ring, detail), "the ring is inside the panel");
        const ripples = FocusChecks.itemsUnder(back, node => node.rippleColor !== undefined);
        compare(ripples.length, 1);
        verify(!ripples[0].focused, "the ripple shows no focus, the ring does");
    }

    // The scroll bar of the tiles keeps its place at the edge of the content
    // when the clip reaches out by the room of a ring.
    function test_theScrollBarKeepsItsPlace() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            provider: provider,
            tileIds: ["first", "second", "third"],
            width: 400,
            height: 300
        });
        waitForRendering(cc);
        const bars = FocusChecks.itemsUnder(cc, node => node.orientation === Qt.Vertical && node.minimumSize !== undefined && node.policy !== undefined);
        compare(bars.length, 1, "the control center has one vertical scroll bar");
        const bar = bars[0];
        const pad = Appearance.padding + 1;
        const p = bar.mapToItem(cc, 0, 0);
        fuzzyCompare(p.x + bar.width, cc.width - pad, 0.5);
        fuzzyCompare(p.y, pad, 0.5);
        fuzzyCompare(bar.height, cc.height - 2 * pad, 0.5);
        for (const id of ["first", "second", "third"]) {
            const tile = findChild(cc, id);
            verify(tile.mapToItem(cc, tile.width, 0).x <= p.x, "the scroll bar has its own room next to " + id);
        }
    }

    // The bar is at the left in a right-to-left layout, and it covers no tile
    // there.
    function test_theScrollBarHasItsRoomInAMirroredLayout() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            provider: provider,
            tileIds: ["first", "second", "third"],
            width: 400,
            height: 300
        });
        cc.LayoutMirroring.enabled = true;
        waitForRendering(cc);
        const bar = FocusChecks.itemsUnder(cc, node => node.orientation === Qt.Vertical && node.minimumSize !== undefined && node.policy !== undefined)[0];
        const x = bar.mapToItem(cc, bar.width, 0).x;
        verify(x < cc.width / 2, "the bar is at the left");
        for (const id of ["first", "second", "third"])
            verify(findChild(cc, id).mapToItem(cc, 0, 0).x >= x, "the scroll bar has its own room next to " + id);
    }

    Component {
        id: networkTileComp

        NetworkTile {}
    }

    Component {
        id: networkHostComp

        QtObject {
            property var devices: []
            readonly property int deviceCount: devices.length
            property bool available: true
            property bool networkingEnabled: true
            property bool wirelessHardwareEnabled: true
            property bool wirelessEnabled: true
            property int connectivity: 0
            property string primaryConnectionType: ""
            signal deviceAdded(var device)
            signal deviceRemoved(var device)
            function deviceAt(index: int): var {
                return devices[index] ?? null;
            }
        }
    }

    Component {
        id: networkDeviceComp

        QtObject {
            property int deviceType: 2
            property bool managed: true
        }
    }

    // A computer with only an Ethernet port has no Wi-Fi to turn on. The tile
    // is dim and says no state.
    function test_theWifiTileNeedsAWifiAdapter() {
        const host = createTemporaryObject(networkHostComp, testCase, {
            devices: [
                {
                    deviceType: 1,
                    managed: true
                }
            ]
        });
        const tile = createTemporaryObject(networkTileComp, testCase, {
            serviceHost: host
        });
        verify(!tile.available, "no Wi-Fi adapter");
        verify(tile.opacity < 1);
        verify(!findChild(tile, "tileSublabel").visible);
        host.devices = [
            {
                deviceType: 2,
                managed: true
            }
        ];
        verify(tile.available, "a Wi-Fi adapter");
        verify(findChild(tile, "tileSublabel").visible);
        host.networkingEnabled = false;
        verify(!tile.available);
    }

    // A change of a device that is there also counts.
    function test_theWifiTileFollowsItsAdapter() {
        const device = createTemporaryObject(networkDeviceComp, testCase, {
            managed: false
        });
        const tile = createTemporaryObject(networkTileComp, testCase, {
            serviceHost: createTemporaryObject(networkHostComp, testCase, {
                devices: [device]
            })
        });
        verify(!tile.available, "the network service does not manage the adapter");
        device.managed = true;
        verify(tile.available);
    }

    function test_shelfReflowsWithoutRecreatingControls() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            provider: provider,
            tileIds: ["toggle", "slider"],
            width: 1000,
            height: 400
        });
        const slider = findChild(cc, "slider");
        verify(slider);
        slider.value = 57;
        compare(slider.parent.objectName, "levelsGrid");
        cc.width = 400;
        compare(cc.shelf, false);
        tryVerify(() => slider.mapToItem(cc, 0, 0).y > findChild(cc, "toggle").mapToItem(cc, 0, 0).y);
        compare(findChild(cc, "slider"), slider);
        compare(slider.value, 57);
        cc.width = 1000;
        compare(slider.parent.objectName, "levelsGrid");
    }

    function test_the_default_panel_is_compact() {
        const cc = createTemporaryObject(controlCenterComp, testCase);
        compare(cc.panelWidth, 364);
        compare(cc.shelf, false);
    }

    function test_split_action_does_not_toggle_when_opening_details() {
        const tile = createTemporaryObject(toggleComp, testCase, {
            width: 320,
            height: 58,
            detailPanelId: "network"
        });
        let toggles = 0;
        let details = 0;
        tile.toggled.connect(() => ++toggles);
        tile.detailRequested.connect(() => ++details);
        mouseClick(tile, 300, 29);
        compare(details, 1);
        compare(toggles, 0);
        mouseClick(tile, 100, 29);
        compare(toggles, 1);
        tile.available = false;
        mouseClick(tile, 300, 29);
        mouseClick(tile, 100, 29);
        compare(details, 2, "unavailable services still open troubleshooting details");
        compare(toggles, 1);
    }

    function test_controls_span_the_row() {
        const toggle = createTemporaryObject(toggleComp, testCase);
        const slider = createTemporaryObject(sliderComp, testCase);
        compare(toggle.spansRow, true, "a connection spans the row");
        compare(slider.spansRow, true, "a range spans both columns");
    }

    function test_host_stretches_every_rail() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            "provider": provider,
            "tileIds": ["toggle", "slider"]
        });
        verify(cc, "ControlCenter instantiates");

        // The list is the tiles' parent, so its children are the rails in
        // declared order (plus the layout's own internals, which carry no
        // spansRow).
        const tiles = [];
        function collect(item) {
            for (const child of item.children) {
                if (child.spansRow !== undefined)
                    tiles.push(child);
                else
                    collect(child);
            }
        }
        collect(cc);
        compare(tiles.length, 2, "both tiles were materialized into the grid");
        for (let k = 0; k < tiles.length; ++k) {
            compare(tiles[k].Layout.fillWidth, true, "tile " + k + " fills its column");
            // The one that matters: a card keeps its own height. With
            // fillHeight the grid divides the surface between the cards, and
            // on a tall surface each becomes a slab with a glyph at the top
            // and a label at the bottom.
            compare(tiles[k].Layout.fillHeight, false, "tile " + k + " keeps its own height");
        }
        // A range takes both columns; a toggle takes one.
        for (let m = 0; m < tiles.length; ++m)
            compare(tiles[m].Layout.columnSpan, 1, "tile " + m + " spans the single column");
    }
}
