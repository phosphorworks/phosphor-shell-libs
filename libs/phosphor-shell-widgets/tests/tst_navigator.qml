// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Theme
import Phosphor.Widgets
import "../../../tests/qml/FocusChecks.js" as FocusChecks

TestCase {
    id: testCase
    name: "WorkspaceNavigator"
    when: windowShown
    visible: true
    width: 680
    height: 450
    Component {
        id: navigatorComponent
        WorkspaceNavigator {
            width: 620
            height: 300
        }
    }
    Component {
        id: mapComponent
        QtObject {
            property int mode: 2
            property var windows: []
            property var cells: []
            property var lens: ({
                    x: 0,
                    w: 0.2
                })
            property int overflowLeft: 0
            property int overflowRight: 17
            property int stripExtentPx: 10000
            property real aspect: 1.8
            property string activated: ""
            property var tabbedCalls: []
            signal changed
            function activateNavigationWindow(id) {
                activated = id;
            }
            function tabCell(fromId, toId) {
                tabbedCalls = tabbedCalls.concat([
                    {
                        "from": fromId,
                        "to": toId
                    }
                ]);
            }
        }
    }
    function populate(count) {
        const map = createTemporaryObject(mapComponent, testCase);
        let windows = [];
        for (let i = 0; i < count; i++)
            windows.push({
                id: "w" + i,
                windowId: "w" + i,
                title: "Document " + i,
                appId: "editor",
                focused: i === 0,
                occupied: true,
                t: i / count,
                x: i / 3,
                y: 0,
                w: 1 / 3,
                h: 1,
                stack: 1,
                columnIndex: i,
                offscreen: i > 2
            });
        map.windows = windows;
        map.cells = windows.slice(0, 3);
        return map;
    }
    Component {
        id: miniatureComponent
        PlacementMiniature {
            width: 140
            height: 80
        }
    }
    function test_viewportMarkerFollowsTheScrollingAxis() {
        const map = populate(4);
        map.lens = {
            x: 0,
            y: 0.5,
            w: 1,
            h: 0.5,
            vertical: true
        };
        const mini = createTemporaryObject(miniatureComponent, testCase, {
            model: map
        });
        const lens = findChild(mini, "viewport-lens");
        verify(mini.vertical);
        compare(lens.x, 0);
        compare(lens.y, 40);
        compare(lens.width, 140);
        compare(lens.height, 40);
        map.lens = {
            x: 0.5,
            y: 0,
            w: 0.5,
            h: 1,
            vertical: false
        };
        tryCompare(mini, "vertical", false);
        tryCompare(lens, "x", 70);
        tryCompare(lens, "y", 0);
        tryCompare(lens, "width", 70);
        tryCompare(lens, "height", 80);
    }
    function test_manyWindowsStayBoundedAndKeyboardReachesLast() {
        const map = populate(20);
        const nav = createTemporaryObject(navigatorComponent, testCase, {
            map: map
        });
        waitForRendering(nav);
        nav.forceActiveFocus();
        tryCompare(nav, "selectedIndex", 0);
        keyClick(Qt.Key_End);
        compare(nav.selectedId, "w19");
        const strip = findChild(nav, "windowStrip");
        const titles = findChild(nav, "windowTitles");
        verify(strip.contentX > 0);
        verify(titles.contentY > 0);
        verify(titles.height <= 250);
        compare(strip.count, 20);
        verify(strip.itemAtIndex(19).width >= 104);
        keyClick(Qt.Key_Return);
        compare(map.activated, "w19");
        keyClick(Qt.Key_Home);
        compare(nav.selectedId, "w0");
    }
    // The cursor of the arrow keys is keyboard focus: the ring outside the
    // card, whole inside the clip of each list, and no text edge.
    function test_cursorRingShowsWholeInEachList() {
        const map = populate(4);
        const nav = createTemporaryObject(navigatorComponent, testCase, {
            map: map
        });
        waitForRendering(nav);
        nav.forceActiveFocus();
        keyClick(Qt.Key_Home);
        tryCompare(nav, "selectedIndex", 0);
        for (const name of ["windowTitles", "windowStrip"]) {
            const list = findChild(nav, name);
            const card = list.itemAtIndex(0);
            verify(card.cursor, name);
            const ring = findChild(card, "card-focus-ring");
            verify(ring !== null && ring.visible, name);
            verify(!findChild(card, "card-selection-bar").visible, name);
            verify(!Qt.colorEqual(card.background.border.color, Appearance.text), name);
            const p = ring.mapToItem(list, 0, 0);
            verify(p.x >= 0 && p.y >= 0, name + " ring at " + p.x + ", " + p.y);
            verify(p.x + ring.width <= list.width && p.y + ring.height <= list.height, name + " ring ends inside the list");
            // The rendered list shows the ring at its left edge.
            waitForRendering(list);
            const image = grabImage(list);
            const shown = image.pixel(Math.round(p.x) + 1, Math.round(p.y + ring.height / 2));
            const focus = Appearance.focus;
            verify(Math.hypot(shown.r - focus.r, shown.g - focus.g, shown.b - focus.b) < 0.05, name + " shows " + shown + " at the ring, not " + focus);
            // Another card is not the cursor.
            const other = list.itemAtIndex(1);
            verify(!other.cursor && !findChild(other, "card-focus-ring").visible, name);
        }
    }
    Component {
        id: cardComponent
        WindowMapCard {
            width: 200
            height: 120
            windowInfo: ({
                    appId: "editor",
                    title: "Notes"
                })
        }
    }
    // A program chooses the title of its window, so the tooltip shows markup as text.
    function test_theTooltipShowsMarkupAsText() {
        const title = "<b>Notes</b> <img src=\"none\">";
        const card = createTemporaryObject(cardComponent, testCase, {
            windowInfo: {
                appId: "editor",
                title: title
            }
        });
        const tip = findChild(card, "window-map-card-tooltip");
        verify(tip, "the card has a tooltip of its own");
        verify(!tip.shown);
        // The offscreen platform gives no hover.
        tip.shown = true;
        tryCompare(tip, "opened", true);
        compare(tip.text, title);
        compare(tip.contentItem.text, title);
        compare(tip.contentItem.textFormat, Text.PlainText);
        tip.shown = false;
        tryCompare(tip, "visible", false);
    }
    // The ring of the last card shows whole too, after End.
    function test_theLastCursorRingShowsWhole() {
        const map = populate(8);
        const nav = createTemporaryObject(navigatorComponent, testCase, {
            map: map
        });
        waitForRendering(nav);
        nav.forceActiveFocus();
        keyClick(Qt.Key_End);
        tryCompare(nav, "selectedIndex", 7);
        for (const name of ["windowTitles", "windowStrip"]) {
            const list = findChild(nav, name);
            tryVerify(() => list.itemAtIndex(7) !== null, 1000, name);
            const card = list.itemAtIndex(7);
            const ring = findChild(card, "card-focus-ring");
            verify(card.cursor && ring.visible, name);
            tryVerify(() => FocusChecks.ringInside(ring, list), 1000, name + " shows the whole ring of the last card");
        }
    }
    // The ring is keyboard focus: it shows after an arrow key, not when the
    // navigator opens and not after a click. Then the selection is in the
    // text role.
    function test_theRingShowsOnlyAfterAnArrowKey() {
        const map = populate(4);
        const nav = createTemporaryObject(navigatorComponent, testCase, {
            map: map
        });
        waitForRendering(nav);
        nav.forceActiveFocus();
        tryCompare(nav, "selectedIndex", 0);
        const titles = findChild(nav, "windowTitles");
        const ringOf = i => findChild(titles.itemAtIndex(i), "card-focus-ring");
        verify(!ringOf(0).visible, "no ring on open");
        verify(titles.itemAtIndex(0).selected, "the selection is in the text role on open");
        mouseClick(titles.itemAtIndex(1));
        tryCompare(nav, "selectedIndex", 1);
        verify(!ringOf(1).visible, "no ring after a click");
        verify(titles.itemAtIndex(1).selected);
        // The navigator is one Tab stop: a click gives the card no focus,
        // and the next arrow key reaches the navigator, not the list.
        verify(!titles.itemAtIndex(1).activeFocus, "a click gives the card no focus");
        keyClick(Qt.Key_Right);
        tryCompare(nav, "selectedIndex", 2);
        verify(ringOf(2).visible, "a ring after an arrow key");
        verify(titles.itemAtIndex(2).cursor && !titles.itemAtIndex(2).selected);
        // A click after the keys ends the cursor of the keyboard.
        mouseClick(titles.itemAtIndex(3));
        tryCompare(nav, "selectedIndex", 3);
        verify(!ringOf(3).visible, "no ring after a click that follows an arrow key");
        verify(titles.itemAtIndex(3).selected);
    }
    // The cards keep their width: a title row reaches the end of the
    // navigator, and a card of the vertical strip ends 10 px before the end
    // of the strip. The room of the ring is not part of the hit area.
    function test_theCardsKeepTheirSize() {
        const map = populate(4);
        const nav = createTemporaryObject(navigatorComponent, testCase, {
            map: map
        });
        waitForRendering(nav);
        const titles = findChild(nav, "windowTitles");
        const row = titles.itemAtIndex(0);
        const p = row.background.mapToItem(nav, 0, 0);
        fuzzyCompare(p.x + row.background.width, nav.width, 0.5);
        compare(row.background.height, 56);
        verify(!row.contains(Qt.point(1, 1)), "the room of the ring is not the card");
        verify(row.contains(Qt.point(row.width / 2, row.height / 2)));
        map.lens = {
            x: 0,
            y: 0,
            w: 1,
            h: 0.4,
            vertical: true
        };
        const strip = findChild(nav, "windowStrip");
        tryVerify(() => strip.orientation === ListView.Vertical && strip.itemAtIndex(0) !== null);
        const card = strip.itemAtIndex(0);
        const q = card.background.mapToItem(strip, 0, 0);
        fuzzyCompare(q.x + card.background.width, strip.width - 10, 0.5);
        // The card starts where it did before the room of the ring: 5 px in
        // from the edge of the map, and 20 px narrower than the map.
        const r = card.background.mapToItem(strip.parent, 0, 0);
        fuzzyCompare(r.x, 5, 0.5);
        fuzzyCompare(card.background.width, strip.parent.width - 20, 0.5);
        // A row card of the horizontal strip starts 5 px in, as before.
        map.lens = {
            x: 0,
            w: 0.2
        };
        tryVerify(() => strip.orientation === ListView.Horizontal && strip.itemAtIndex(0) !== null);
        const rowCard = strip.itemAtIndex(0);
        const t = rowCard.background.mapToItem(strip.parent, 0, 0);
        fuzzyCompare(t.x, 5, 0.5);
        fuzzyCompare(t.y, 5, 0.5);
        compare(rowCard.background.width, 104);
        compare(rowCard.background.height, 196);
    }
    Component {
        id: otherFocusComponent
        TextInput {
            width: 40
            height: 20
        }
    }
    // The cursor of the keyboard ends when the navigator loses the focus:
    // when the focus comes back, the selection is in the text role until the
    // next arrow key.
    function test_theCursorEndsWhenTheFocusLeaves() {
        const map = populate(3);
        const nav = createTemporaryObject(navigatorComponent, testCase, {
            map: map
        });
        const other = createTemporaryObject(otherFocusComponent, testCase);
        waitForRendering(nav);
        nav.forceActiveFocus();
        keyClick(Qt.Key_Down);
        tryCompare(nav, "selectedIndex", 1);
        const titles = findChild(nav, "windowTitles");
        const ring = findChild(titles.itemAtIndex(1), "card-focus-ring");
        verify(ring.visible);
        other.forceActiveFocus();
        verify(!ring.visible, "no ring without the focus");
        nav.forceActiveFocus();
        verify(!ring.visible, "no ring when the focus comes back");
        verify(titles.itemAtIndex(1).selected);
        // Tab is the keyboard: the navigator is a Tab stop, and the cursor
        // shows its ring when Tab gives the focus back.
        other.forceActiveFocus();
        keyClick(Qt.Key_Tab);
        verify(nav.activeFocus, "Tab reaches the navigator");
        verify(ring.visible, "the cursor shows its ring after Tab");
    }
    // The navigator is a Tab stop, so a screen reader names it: a list of
    // windows that tells the title of the selected window.
    function test_theNavigatorIsANamedListForAScreenReader() {
        const map = populate(3);
        const nav = createTemporaryObject(navigatorComponent, testCase, {
            map: map
        });
        waitForRendering(nav);
        compare(nav.Accessible.role, Accessible.List);
        compare(nav.Accessible.name, "Windows");
        nav.select(1);
        compare(nav.Accessible.description, "Document 1");
    }
    // The keyboard cursor stays when its window goes while the navigator has
    // the focus: the next window takes the cursor and its ring.
    function test_theCursorStaysWhenItsWindowGoes() {
        const map = populate(4);
        const nav = createTemporaryObject(navigatorComponent, testCase, {
            map: map
        });
        waitForRendering(nav);
        const titles = findChild(nav, "windowTitles");
        const shownRings = () => FocusChecks.itemsUnder(titles, node => node.objectName === "card-focus-ring" && node.visible).length;
        nav.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Down);
        tryCompare(nav, "selectedId", "w1");
        tryVerify(() => shownRings() === 1, 2000, "the cursor shows its ring");
        map.windows = map.windows.filter(w => w.windowId !== "w1");
        verify(nav.activeFocus);
        tryVerify(() => nav.selectedIndex >= 0 && nav.selectedId !== "w1");
        tryVerify(() => shownRings() === 1, 2000, "one card shows the ring after its window goes");
    }
    // The room of the ring is part of the size of the card, and not of the
    // card that decides its layout.
    function test_theRoomOfTheRingIsOutsideTheCard() {
        const card = createTemporaryObject(cardComponent, testCase, {
            ringRoom: 4
        });
        compare(card.implicitHeight, 64);
        compare(card.implicitWidth, 208);
        card.height = 96;
        verify(card.horizontal, "a card of 88 px is a row");
        card.height = 108;
        verify(!card.horizontal, "a card of 100 px is a column");
    }
    // A selection that is not the cursor is a state: the text edge and bar,
    // and no focus ring.
    function test_aSelectionThatIsNotTheCursorTakesTheText() {
        const card = createTemporaryObject(cardComponent, testCase, {
            selected: true
        });
        verify(Qt.colorEqual(card.background.border.color, Appearance.text));
        compare(card.background.border.width, 2);
        verify(findChild(card, "card-selection-bar").visible);
        verify(!findChild(card, "card-focus-ring").visible);
        card.cursor = true;
        verify(!findChild(card, "card-selection-bar").visible);
        verify(findChild(card, "card-focus-ring").visible);
    }
    function test_verticalScrollingUsesVerticalWindowStrip() {
        const map = populate(6);
        map.lens = {
            x: 0,
            y: 0,
            w: 1,
            h: 0.4,
            vertical: true
        };
        const nav = createTemporaryObject(navigatorComponent, testCase, {
            map: map
        });
        waitForRendering(nav);
        verify(nav.verticalScrolling);
        const strip = findChild(nav, "windowStrip");
        compare(strip.orientation, ListView.Vertical);
        verify(strip.itemAtIndex(0).row);
        // The card is 104 px, inside a cell with the room of its focus ring.
        compare(strip.itemAtIndex(0).background.height, 104);
        verify(strip.contentHeight > strip.height);
    }
    function test_selectionSurvivesRefreshAndRecoversFromClosedWindow() {
        const map = populate(10);
        const nav = createTemporaryObject(navigatorComponent, testCase, {
            map: map,
            selectOnly: true
        });
        nav.choose(8);
        compare(map.activated, "");
        compare(nav.selectedId, "w8");
        map.windows = map.windows.slice(1);
        tryCompare(nav, "selectedIndex", 7);
        map.windows = map.windows.slice(0, 4);
        tryCompare(nav, "selectedIndex", 0);
        map.windows = [];
        tryCompare(nav, "selectedId", "");
        nav.openSelection();
        compare(map.activated, "");
    }
    function test_shiftDragScrollingStripCardTabsIntoTargetColumn() {
        const map = populate(4);
        const nav = createTemporaryObject(navigatorComponent, testCase, {
            map: map
        });
        waitForRendering(nav);
        const strip = findChild(nav, "windowStrip");
        verify(strip !== null);
        const card0 = strip.itemAtIndex(0);
        const card1 = strip.itemAtIndex(1);
        verify(card0 !== null && card1 !== null);

        const p0 = card0.mapToItem(nav, card0.width * 0.5, card0.height * 0.5);
        const p1 = card1.mapToItem(nav, card1.width * 0.5, card1.height * 0.5);

        // Shift-drag from card0 onto card1 lights card1's tabDropTarget and calls tabCell.
        mousePress(nav, p0.x, p0.y, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(nav, p0.x + 24, p0.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(nav, p1.x, p1.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        verify(card1.tabDropTarget);
        verify(!card0.tabDropTarget);
        const indicator = findChild(card1, "card-tab-drop-indicator");
        verify(indicator !== null && indicator.visible);
        verify(Qt.colorEqual(indicator.children[0].color, Spectrum.target));
        verify(Qt.colorEqual(indicator.children[1].color, Appearance.accent));
        mouseRelease(nav, p1.x, p1.y, Qt.LeftButton, Qt.ShiftModifier);
        compare(map.tabbedCalls.length, 1);
        compare(map.tabbedCalls[0].from, "w0");
        compare(map.tabbedCalls[0].to, "w1");
        verify(!card1.tabDropTarget);

        // Shift-drop onto own card does nothing.
        mousePress(nav, p0.x, p0.y, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(nav, p0.x + 24, p0.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(nav, p0.x, p0.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        verify(!card0.tabDropTarget);
        mouseRelease(nav, p0.x, p0.y, Qt.LeftButton, Qt.ShiftModifier);
        compare(map.tabbedCalls.length, 1);

        // Releasing Shift mid-drag during pointer motion cancels without tabbing.
        mousePress(nav, p0.x, p0.y, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(nav, p0.x + 24, p0.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(nav, p1.x, p1.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        verify(card1.tabDropTarget);
        mouseMove(nav, p1.x + 2, p1.y, -1, Qt.LeftButton, Qt.NoModifier);
        verify(!card1.tabDropTarget);
        mouseRelease(nav, p1.x + 2, p1.y, Qt.LeftButton, Qt.NoModifier);
        compare(map.tabbedCalls.length, 1);

        // Releasing Shift via key event while focused cancels without tabbing.
        nav.forceActiveFocus();
        mousePress(nav, p0.x, p0.y, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(nav, p0.x + 24, p0.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(nav, p1.x, p1.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        verify(card1.tabDropTarget);
        keyRelease(Qt.Key_Shift);
        verify(!card1.tabDropTarget);
        mouseRelease(nav, p1.x, p1.y, Qt.LeftButton, Qt.NoModifier);
        compare(map.tabbedCalls.length, 1);

        // Pressing Escape during a tab drag cancels it cleanly.
        mousePress(nav, p0.x, p0.y, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(nav, p0.x + 24, p0.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(nav, p1.x, p1.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        verify(card1.tabDropTarget);
        keyClick(Qt.Key_Escape);
        verify(!card1.tabDropTarget);
        mouseRelease(nav, p1.x, p1.y, Qt.LeftButton, Qt.ShiftModifier);
        compare(map.tabbedCalls.length, 1);
    }
    function test_shiftDragScrollingStripRejectsSameColumnAndNegativeColumnIndex() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.windows = [
            {
                id: "w0",
                windowId: "w0",
                title: "Tab A",
                appId: "editor",
                focused: true,
                occupied: true,
                t: 0,
                x: 0,
                y: 0,
                w: 1 / 3,
                h: 1,
                stack: 2,
                columnIndex: 0,
                offscreen: false
            },
            {
                id: "w1",
                windowId: "w1",
                title: "Tab B",
                appId: "editor",
                focused: false,
                occupied: true,
                t: 0.3,
                x: 1 / 3,
                y: 0,
                w: 1 / 3,
                h: 1,
                stack: 2,
                columnIndex: 0,
                offscreen: false
            },
            {
                id: "wFloat",
                windowId: "wFloat",
                title: "Floating",
                appId: "term",
                focused: false,
                occupied: true,
                t: 0.7,
                x: 2 / 3,
                y: 0,
                w: 1 / 3,
                h: 1,
                stack: 1,
                columnIndex: -1,
                offscreen: false
            }
        ];
        map.cells = map.windows;
        const nav = createTemporaryObject(navigatorComponent, testCase, {
            map: map
        });
        waitForRendering(nav);
        const strip = findChild(nav, "windowStrip");
        const card0 = strip.itemAtIndex(0);
        const card1 = strip.itemAtIndex(1);
        const cardFloat = strip.itemAtIndex(2);
        verify(card0 !== null && card1 !== null && cardFloat !== null);

        const p0 = card0.mapToItem(nav, card0.width * 0.5, card0.height * 0.5);
        const p1 = card1.mapToItem(nav, card1.width * 0.5, card1.height * 0.5);
        const pFloat = cardFloat.mapToItem(nav, cardFloat.width * 0.5, cardFloat.height * 0.5);

        // Same-column sibling tab is rejected.
        mousePress(nav, p0.x, p0.y, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(nav, p0.x + 24, p0.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(nav, p1.x, p1.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        verify(!card1.tabDropTarget);
        mouseRelease(nav, p1.x, p1.y, Qt.LeftButton, Qt.ShiftModifier);
        compare(map.tabbedCalls.length, 0);

        // Negative columnIndex (floating window) is rejected.
        mousePress(nav, p0.x, p0.y, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(nav, p0.x + 24, p0.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(nav, pFloat.x, pFloat.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        verify(!cardFloat.tabDropTarget);
        mouseRelease(nav, pFloat.x, pFloat.y, Qt.LeftButton, Qt.ShiftModifier);
        compare(map.tabbedCalls.length, 0);
    }
    Component {
        id: iconCardComponent
        WindowMapCard {
            width: 180
            height: 120
        }
    }
    function test_windowMapCardUsesIconNameAndFallsBackWithoutHardcodedHeuristics() {
        // Explicit iconName prop takes precedence over windowInfo.iconName and appId.
        const card = createTemporaryObject(iconCardComponent, testCase, {
            iconName: "custom-editor-icon",
            windowInfo: {
                windowId: "org.example.kate|view-1",
                appId: "org.kde.kate",
                iconName: "text-editor",
                title: "Notes",
                occupied: true
            }
        });
        waitForRendering(card);
        compare(card.appIcon, "custom-editor-icon");
        // Offscreen platform has no live Wayland capture: falls back cleanly.
        verify(!card.hasLiveFrame);

        // Clearing explicit iconName falls back to windowInfo.iconName.
        card.iconName = "";
        compare(card.appIcon, "text-editor");

        // Clearing windowInfo.iconName falls back directly to appId with no hardcoded remapping.
        card.windowInfo = {
            windowId: "org.kde.konsole|view-2",
            appId: "org.kde.konsole",
            title: "Shell",
            occupied: true
        };
        compare(card.appIcon, "org.kde.konsole");

        const iconItem = findChild(card, "window-map-card-icon");
        verify(iconItem !== null);
        compare(iconItem.source, "org.kde.konsole");
    }
    function test_placementMiniaturePropagatesIconNameAndGatesLivePreviews() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 1;
        map.cells = [
            {
                id: "w0",
                windowId: "org.example.editor|view-1",
                appId: "org.example.editor",
                iconName: "document-edit",
                title: "Draft",
                x: 0,
                y: 0,
                w: 1,
                h: 1,
                t: 0.5,
                occupied: true,
                focused: true,
                urgent: false
            }
        ];
        const mini = createTemporaryObject(miniatureComponent, testCase, {
            model: map,
            labels: true,
            livePreviews: false
        });
        waitForRendering(mini);
        const iconItem = findChild(mini, "miniature-cell-icon");
        verify(iconItem !== null);
        compare(iconItem.source, "document-edit");

        const thumbOff = findChild(mini, "miniature-cell-thumbnail");
        verify(thumbOff !== null);
        verify(!thumbOff.active);
        verify(!thumbOff.hasFrame);

        mini.livePreviews = true;
        waitForRendering(mini);
        verify(thumbOff.active);
        verify(!thumbOff.hasFrame);

        // Removing iconName falls back cleanly to appId.
        map.cells = [
            {
                id: "w0",
                windowId: "org.example.editor|view-1",
                appId: "org.example.editor",
                title: "Draft",
                x: 0,
                y: 0,
                w: 1,
                h: 1,
                t: 0.5,
                occupied: true,
                focused: true,
                urgent: false
            }
        ];
        map.changed();
        waitForRendering(mini);
        compare(iconItem.source, "org.example.editor");
    }
    function test_scrollingStripGatesLivePreviewsToViewportDelegates() {
        const map = populate(12);
        const nav = createTemporaryObject(navigatorComponent, testCase, {
            map: map
        });
        waitForRendering(nav);
        const strip = findChild(nav, "windowStrip");
        verify(strip !== null);
        // Ensure cached off-viewport delegates stay materialized when scrolling.
        strip.cacheBuffer = 600;
        strip.forceLayout();
        waitForRendering(nav);

        const visibleCard = strip.itemAtIndex(0);
        verify(visibleCard !== null);
        verify(visibleCard.inViewport);
        verify(visibleCard.livePreview);
        const visibleThumb = findChild(visibleCard, "window-map-card-thumbnail");
        verify(visibleThumb !== null);
        verify(visibleThumb.active);

        // Scroll past card 0 so it stays alive in cacheBuffer while off-viewport.
        strip.contentX = 250;
        strip.forceLayout();
        tryCompare(visibleCard, "inViewport", false);
        verify(!visibleCard.livePreview);
        verify(!visibleThumb.active);
    }
}
