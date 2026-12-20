// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Theme
import Phosphor.Widgets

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
