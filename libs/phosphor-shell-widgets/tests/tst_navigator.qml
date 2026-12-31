// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtTest
import Phosphor.Design as Design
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
            property int currentDesktop: 0
            property var calls: []
            property var tabbedCalls: []
            signal changed
            function activate(id) {
                activated = id;
            }
            function activateNavigationWindow(id) {
                activated = id;
            }
            function moveCell(fromId, toId) {
                calls = calls.concat([["move", fromId, toId]]);
            }
            function placeNavigationWindowInZone(id, zone) {
                calls = calls.concat([["place", id, zone]]);
            }
            function moveNavigationWindowToDesktop(id, index) {
                calls = calls.concat([["desktop", id, index]]);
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
    // No row of the list of names takes the focus, so a new window leaves it where it is.
    function test_aNewWindowLeavesTheFocusOfTheNavigator() {
        const map = populate(4);
        const navigator = createTemporaryObject(navigatorComponent, testCase, {
            map: map
        });
        waitForRendering(navigator);
        navigator.forceActiveFocus(Qt.TabFocusReason);
        const before = navigator.Window.window.activeFocusItem;
        verify(before && navigator.activeFocus);
        const list = findChild(navigator, "windowTitles");
        const count = list.count;
        map.windows = [Object.assign({}, map.windows[0], {
                id: "new",
                windowId: "new",
                title: "A new window",
                focused: false
            })].concat(map.windows);
        map.changed();
        tryCompare(list, "count", count + 1);
        waitForRendering(navigator);
        compare(navigator.Window.window.activeFocusItem, before);
        verify(!list.activeFocus);
    }
    Component {
        id: miniatureComponent
        PlacementMiniature {
            width: 140
            height: 80
        }
    }
    // A strip of 1.5 screens: three columns, each half a screen, and two of them are in view. The cells are
    // parts of the screen, and the lens is a part of the strip. The miniature draws only the cells.
    function test_aWideStripFillsTheMiniatureWithItsVisibleColumns_data() {
        return [
            {
                tag: "across",
                vertical: false
            },
            {
                tag: "down",
                vertical: true
            }
        ];
    }
    function test_aWideStripFillsTheMiniatureWithItsVisibleColumns(data) {
        const map = populate(3);
        const place = i => data.vertical ? {
                x: 0,
                y: i / 2,
                w: 1,
                h: 1 / 2
            } : {
                x: i / 2,
                y: 0,
                w: 1 / 2,
                h: 1
            };
        map.windows = map.windows.map((window, i) => Object.assign({}, window, place(i), {
                stripT: i / 3,
                offscreen: i > 1
            }));
        map.cells = map.windows.slice(0, 2);
        map.lens = data.vertical ? {
            x: 0,
            y: 0,
            w: 1,
            h: 2 / 3,
            vertical: true
        } : {
            x: 0,
            y: 0,
            w: 2 / 3,
            h: 1,
            vertical: false
        };
        const mini = createTemporaryObject(miniatureComponent, testCase, {
            model: map
        });
        compare(mini.vertical, data.vertical);
        const items = Array.from(mini.children).filter(item => item.visible && item.width > 0 && item.height > 0);
        const cells = items.filter(item => item.cellId !== undefined);
        compare(cells.length, 2);
        // The length of an item along the strip, as a part of the miniature.
        const lengthOf = item => data.vertical ? item.height / mini.height : item.width / mini.width;
        for (const cell of cells)
            tryVerify(() => Math.abs(lengthOf(cell) - 1 / 2) < 0.05, 2000, "a column has half of the miniature: " + lengthOf(cell));
        verify(!items.some(item => Math.abs(lengthOf(item) - 2 / 3) < 0.05), "nothing has the length of the lens");
        // The strip can turn while the miniature shows it.
        map.lens = {
            x: 0,
            y: 0,
            w: data.vertical ? 2 / 3 : 1,
            h: data.vertical ? 1 : 2 / 3,
            vertical: !data.vertical
        };
        compare(mini.vertical, !data.vertical);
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
    Component {
        id: keycapComponent
        Keycap {
            text: "A"
        }
    }
    // In a row, the name of the app and the title have one size.
    function test_theTextsOfACardFollowTheTextSize() {
        const labels = card => findChild(card, "window-map-card-labels").children.filter(item => item.font !== undefined);
        const texts = [...labels(createTemporaryObject(cardComponent, testCase)), ...labels(createTemporaryObject(cardComponent, testCase, {
                row: true
            })), createTemporaryObject(keycapComponent, testCase).children[0]];
        const sizes = () => texts.map(text => text.font.pixelSize);
        Design.Metrics.textScale = 1;
        compare(sizes(), [11, 9, 11, 11, 9]);
        Design.Metrics.textScale = 1.15;
        const larger = sizes();
        Design.Metrics.textScale = 1;
        compare(larger, [13, 10, 13, 13, 10]);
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
    // The selection keeps its edge below the pointer. A card in a row has the roles of the design.
    function test_theCardShowsThePointer_data() {
        const rows = [];
        for (const row of [false, true])
            for (const selected of [false, true])
                rows.push({
                    "tag": (row ? "row" : "column") + (selected ? ", selected" : ""),
                    "row": row,
                    "selected": selected
                });
        return rows;
    }
    function test_theCardShowsThePointer(data) {
        const card = createTemporaryObject(cardComponent, testCase, {
            selected: data.selected,
            row: data.row
        });
        const cover = findChild(card, "card-hover");
        const look = () => {
            const ground = card.background;
            compare(ground.border.width, data.selected ? 2 : 1);
            if (data.row) {
                compare(ground.radius, Design.Metrics.radiusControl);
                verify(Qt.colorEqual(ground.color, data.selected ? Design.Theme.card : Design.Theme.surface));
                verify(Qt.colorEqual(ground.border.color, data.selected ? Design.Theme.accent : Design.Theme.line));
            } else if (data.selected) {
                verify(Qt.colorEqual(ground.border.color, Appearance.text));
            }
        };
        card.hoverEnabled = true;
        mouseMove(testCase, testCase.width - 1, testCase.height - 1);
        tryVerify(() => cover.color.a === 0);
        verify(!cover.shown);
        look();
        mouseMove(card, card.width / 2, card.height / 2);
        tryVerify(() => Qt.colorEqual(cover.color, Design.Theme.hover));
        look();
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
    function test_theUrgentMarkOfARowCoversNoText() {
        const card = createTemporaryObject(cardComponent, testCase, {
            row: true,
            width: 160,
            height: 48,
            windowInfo: {
                windowId: "w1",
                title: "A long title that does not fit in the row of this card",
                urgent: true,
                occupied: true
            }
        });
        waitForRendering(card);
        const mark = findChild(card, "window-map-card-urgent"), labels = findChild(card, "window-map-card-labels");
        verify(mark.visible);
        verify(labels.width > 0);
        verify(labels.x + labels.width <= mark.x);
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

    // ── The navigator ──

    function init() {
        failOnWarning(/Binding loop detected/);
    }

    function navigatorOf(map, properties) {
        const nav = createTemporaryObject(navigatorComponent, testCase, Object.assign({
            "map": map
        }, properties ?? {}));
        waitForRendering(nav);
        return nav;
    }
    function tiles(nav) {
        return FocusChecks.itemsUnder(nav, node => node.objectName === "window-map-tile");
    }
    function tileOf(nav, id) {
        return tiles(nav).find(tile => tile.windowId === id) ?? null;
    }
    function cursorOf(tile) {
        return findChild(tile, "window-map-tile-cursor");
    }
    function rowOf(nav, index) {
        return findChild(nav, "windowTitles").itemAtIndex(index);
    }
    function centerOf(item, nav) {
        return item.mapToItem(nav, item.width / 2, item.height / 2);
    }
    // Zones side by side. The window with the index of a zone is in it, or it is empty.
    function zones(ids) {
        const map = createTemporaryObject(mapComponent, testCase, {
            "mode": 0,
            "lens": ({})
        });
        map.cells = ids.map((id, i) => ({
                    "id": "zone-" + i,
                    "zoneNumber": i + 1,
                    "windowId": id,
                    "title": id ? "Title " + id : "",
                    "appId": "editor",
                    "occupied": id !== "",
                    "x": i / ids.length,
                    "y": 0,
                    "w": 1 / ids.length,
                    "h": 1
                }));
        map.windows = map.cells.filter(cell => cell.windowId).map((cell, i) => Object.assign({}, cell, {
                "id": cell.windowId,
                "focused": i === 0
            }));
        return map;
    }
    function drag(nav, from, to, modifiers) {
        mousePress(nav, from.x, from.y, Qt.LeftButton, modifiers);
        mouseMove(nav, from.x + 24, from.y, -1, Qt.LeftButton, modifiers);
        mouseMove(nav, to.x, to.y, -1, Qt.LeftButton, modifiers);
    }
    function drop(nav, to, modifiers) {
        mouseRelease(nav, to.x, to.y, Qt.LeftButton, modifiers);
    }

    function test_theKeysMoveTheCursorAndEnterGivesTheFocus() {
        const map = populate(20);
        const nav = navigatorOf(map);
        nav.forceActiveFocus();
        tryCompare(nav, "selectedIndex", 0);
        keyClick(Qt.Key_Right);
        compare(nav.selectedId, "w1");
        keyClick(Qt.Key_Down);
        compare(nav.selectedId, "w2");
        keyClick(Qt.Key_Left);
        keyClick(Qt.Key_Up);
        compare(nav.selectedId, "w0");
        keyClick(Qt.Key_Up);
        compare(nav.selectedId, "w0", "the cursor stops at the first window");
        keyClick(Qt.Key_End);
        compare(nav.selectedId, "w19");
        const titles = findChild(nav, "windowTitles");
        compare(titles.count, 20);
        verify(titles.contentY > 0, "a long list scrolls to the cursor");
        verify(titles.height <= nav.height);
        const strip = findChild(nav, "windowStrip");
        const tile = tileOf(nav, "w19");
        const p = tile.mapToItem(strip, 0, 0);
        verify(p.x >= 0 && p.x + tile.width <= strip.width, "the strip shows the window of the cursor");
        keyClick(Qt.Key_Return);
        compare(map.activated, "w19");
        keyClick(Qt.Key_Home);
        compare(nav.selectedId, "w0");
        compare(strip.contentX, 0);
    }
    // The strip starts with the part that is on the screen, in the sizes of the screen.
    function test_theStripStartsWithThePartOnTheScreen() {
        const map = populate(9);
        const at = shift => map.windows.map((window, i) => Object.assign({}, window, {
                    "x": (i - shift) / 3,
                    "focused": i === shift
                }));
        map.windows = at(3);
        const nav = navigatorOf(map);
        const strip = findChild(nav, "windowStrip");
        // The screen is in the center of its card.
        const left = id => tileOf(nav, id).mapToItem(strip, 0, 0).x - tileOf(nav, id).parent.x;
        tryCompare(nav, "selectedId", "w3");
        fuzzyCompare(left("w3"), 4, 1);
        verify(tileOf(nav, "w3").width > 80, "a third of the screen is a third of the picture");
        const view = findChild(nav, "window-map-view");
        fuzzyCompare(view.x / view.parent.width, 1 / 3, 0.01);
        fuzzyCompare(view.width / view.parent.width, 1 / 3, 0.01);
        // The strip follows the screen until the user moves it.
        map.windows = at(6);
        tryVerify(() => Math.abs(left("w6") - 4) <= 1);
        mouseClick(findChild(nav, "window-map-previous"));
        compare(nav.selectedId, "w2");
        fuzzyCompare(left("w2"), 4, 1);
        compare(map.activated, "", "a step gives no focus");
        map.windows = at(6);
        wait(20);
        fuzzyCompare(left("w2"), 4, 1);
        mouseClick(findChild(nav, "window-map-next"));
        compare(nav.selectedId, "w3");
        verify(findChild(nav, "window-map-previous").text !== "" && findChild(nav, "window-map-next").text !== "");
    }
    function test_theWheelMovesTheStrip() {
        const map = populate(9);
        const nav = navigatorOf(map);
        const strip = findChild(nav, "windowStrip");
        tryCompare(nav, "selectedIndex", 0);
        compare(strip.contentX, 0);
        mouseWheel(nav, 60, 60, 0, -120);
        tryVerify(() => strip.contentX > 20);
        // A new title moves nothing.
        const before = strip.contentX;
        map.windows = map.windows.map(window => Object.assign({}, window, {
                "title": "New " + window.title
            }));
        wait(50);
        fuzzyCompare(strip.contentX, before, 1);
        for (let i = 0; i < 30; ++i)
            mouseWheel(nav, 60, 60, 0, -120);
        fuzzyCompare(strip.contentX, strip.contentWidth - strip.width, 1);
        compare(nav.selectedIndex, 0);
    }
    function test_aVerticalStripMovesDown() {
        const map = populate(6);
        map.lens = {
            x: 0,
            y: 0,
            w: 1,
            h: 0.4,
            vertical: true
        };
        map.windows = map.windows.map((window, i) => Object.assign({}, window, {
                "x": 0,
                "y": i / 2,
                "w": 1,
                "h": 0.5
            }));
        const nav = navigatorOf(map);
        verify(nav.verticalScrolling);
        const strip = findChild(nav, "windowStrip");
        verify(strip.contentHeight > 2.5 * strip.height);
        compare(strip.contentWidth, strip.width);
        nav.forceActiveFocus();
        keyClick(Qt.Key_End);
        const tile = tileOf(nav, "w5");
        const p = tile.mapToItem(strip, 0, 0);
        verify(p.y >= 0 && p.y + tile.height <= strip.height);
        compare(strip.contentX, 0);
        mouseWheel(nav, 60, 60, 0, 120);
        tryVerify(() => strip.contentY < strip.contentHeight - strip.height - 5);
    }
    // A column of tabs shows its active tab, and the tab of the cursor when that is another one. A
    // minimized window is in the list only.
    function test_aColumnOfTabsShowsOneWindow() {
        const map = populate(4);
        const window = (from, properties) => Object.assign({}, from, properties);
        const [a, b, c, d] = map.windows;
        map.windows = [a, window(b, {
                "columnIndex": 0,
                "x": 0,
                "hidden": true
            }), window(c, {
                "x": 1 / 3,
                "h": 0.25
            }), window(d, {
                "minimized": true
            })];
        const nav = navigatorOf(map);
        const shown = () => tiles(nav).map(tile => tile.windowId);
        tryCompare(nav, "selectedIndex", 0);
        compare(shown(), ["w0", "w2"]);
        const strip = findChild(nav, "windowStrip");
        fuzzyCompare(tileOf(nav, "w2").height + 8, 0.25 * strip.height, 1);
        compare(findChild(nav, "windowTitles").count, 4);
        nav.select(1);
        compare(shown(), ["w1", "w2"]);
        verify(rowOf(nav, 1).description.includes("behind another tab"), rowOf(nav, 1).description);
        nav.select(3);
        compare(shown(), ["w0", "w2"]);
        verify(rowOf(nav, 3).highlighted);
        verify(rowOf(nav, 3).description.includes("minimized"));
        compare(rowOf(nav, 3).place, "minimized");
    }
    // An urgent window can be off the screen or minimized too, and the user must see both.
    function test_aWindowIsUrgentAndHasAPlace() {
        const map = populate(5);
        const states = [
            {
                "x": -0.5,
                "w": 0.5,
                "offscreen": true
            },
            {
                "x": 0,
                "offscreen": false
            },
            {
                "x": 1,
                "offscreen": true,
                "urgent": true
            },
            {
                "x": -0.5,
                "w": 0.5,
                "offscreen": true,
                "minimized": true,
                "urgent": true
            }
        ];
        map.windows = map.windows.map((window, i) => Object.assign({}, window, states[i] ?? {}));
        const nav = navigatorOf(map);
        compare([0, 1, 2, 3].map(i => rowOf(nav, i).place), ["before", "", "after", "minimized"]);
        compare([0, 1, 2, 3].map(i => rowOf(nav, i).urgent), [false, false, true, true]);
        const icon = i => findChild(rowOf(nav, i), "window-map-row-place");
        compare([0, 1, 2, 3].map(i => icon(i).name), ["arrowLeft", "", "arrowRight", "minimize"]);
        compare([0, 1, 2, 3].map(i => icon(i).visible), [true, false, true, true]);
        compare([0, 1, 2, 3].map(i => findChild(rowOf(nav, i), "window-map-row-urgent").visible), [false, false, true, true]);
        const tile = i => tileOf(nav, "w" + i);
        compare([0, 1, 2].map(i => findChild(tile(i), "window-map-tile-urgent").visible), [false, false, true]);
        compare([0, 1, 2].map(i => findChild(tile(i), "window-map-tile-window").opacity), [0.5, 1, 0.5]);
        map.lens = Object.assign({}, map.lens, {
            "vertical": true
        });
        map.windows = [Object.assign({}, map.windows[0], {
                "x": 0,
                "y": -1,
                "h": 1
            }), Object.assign({}, map.windows[2], {
                "x": 0,
                "y": 1
            })];
        tryVerify(() => rowOf(nav, 1)?.key === "w2");
        compare([0, 1].map(i => rowOf(nav, i).place), ["before", "after"]);
        compare([0, 1].map(i => icon(i).name), ["arrowUp", "arrowDown"]);
    }
    // The map of the zones does not tell that a window is minimized. The owner gives these windows.
    function test_aMinimizedWindowIsOnlyInTheList() {
        const map = zones(["app|a", "app|b"]);
        const nav = navigatorOf(map, {
            "minimized": [
                {
                    "windowId": "a",
                    "title": "Title a",
                    "minimized": true
                },
                {
                    "windowId": "other",
                    "title": "Other",
                    "minimized": true
                }
            ]
        });
        compare(nav.windows.map(window => window.windowId), ["app|a", "app|b", "other"]);
        compare([0, 1, 2].map(i => rowOf(nav, i).place), ["minimized", "", "minimized"]);
        compare(tiles(nav).map(tile => tile.windowId), ["", "app|b"], "its zone is empty");
        compare(nav.pictureOf(map, [], nav.minimized, "").length, 1);
        // The selection of a minimized window does not put it in its zone.
        nav.select(0);
        compare(tiles(nav)[0].windowId, "");
        // A tile layout has no empty places.
        map.mode = 1;
        tryVerify(() => tiles(nav).length === 1);
        map.cells = [];
        map.windows = [];
        tryVerify(() => tiles(nav).length === 0);
        verify(FocusChecks.itemsUnder(nav, node => node.text === "No windows on the screen" && node.visible).length > 0);
    }
    // The map tells for a zone that one of its windows asks. The window in front has the dot for one behind it. A
    // minimized window is only in the list, so its zone has no dot.
    function test_aZoneHasTheDotOfItsWindows() {
        const map = zones(["app|a", "app|b"]);
        map.cells = map.cells.map((cell, at) => Object.assign({}, cell, {
                "urgent": at === 0
            }));
        const ask = Object.assign({}, map.cells[0], {
            "id": "c",
            "windowId": "app|c",
            "title": "Title c",
            "zoneNumber": 1,
            "zoneIds": [map.cells[0].id],
            "urgent": true
        });
        map.windows = map.cells.map(cell => Object.assign({}, cell, {
                "zoneIds": [cell.id],
                "urgent": false
            })).concat([ask]);
        const nav = navigatorOf(map);
        const dots = () => tiles(nav).map(tile => findChild(tile, "window-map-tile-urgent").visible);
        compare(tiles(nav).map(tile => tile.windowId), ["app|a", "app|b"]);
        compare(dots(), [true, false]);
        verify(tiles(nav)[0].description.endsWith("windows behind it that need attention: Title c"), tiles(nav)[0].description);
        nav.minimized = [
            {
                "windowId": "c",
                "title": "Title c",
                "minimized": true,
                "urgent": true
            }
        ];
        tryVerify(() => !dots()[0]);
        verify(!tiles(nav)[0].description.includes("attention"), tiles(nav)[0].description);
        // The zone is empty when all of its windows are minimized.
        nav.minimized = ["a", "c"].map(id => ({
                    "windowId": id,
                    "title": id,
                    "minimized": true,
                    "urgent": id === "c"
                }));
        tryCompare(tiles(nav)[0], "windowId", "");
        compare(dots(), [false, false]);
    }
    // The picture has no tabs, so the window in front of a tab group has the dot for the other ones.
    function test_aTabGroupHasTheDotOfItsWindows() {
        const map = populate(3);
        const group = asking => map.windows.slice(0, 3).map((window, at) => Object.assign({}, window, {
                    "columnIndex": at === 2 ? 1 : 0,
                    "hidden": at === 1,
                    "x": at === 2 ? 1 / 3 : 0,
                    "offscreen": false,
                    "urgent": at === asking
                }));
        map.windows = group(1);
        const nav = navigatorOf(map);
        const dots = () => tiles(nav).map(tile => findChild(tile, "window-map-tile-urgent").visible);
        compare(tiles(nav).map(tile => tile.windowId), ["w0", "w2"]);
        compare(dots(), [true, false]);
        verify(tiles(nav)[0].description.endsWith("tabs that need attention: Document 1"), tiles(nav)[0].description);
        map.windows = group(2);
        tryVerify(() => !dots()[0]);
        compare(dots(), [false, true]);
        map.windows = group(-1);
        tryVerify(() => !dots()[1]);
        compare(dots(), [false, false]);
    }
    // The map can miss that a tab is minimized, and only the owner tells it. The group keeps its place, with
    // a tab that is not minimized.
    function test_aTabGroupWithAMinimizedTabKeepsItsPlace() {
        const map = populate(4);
        map.windows = map.windows.slice(0, 4).map((window, at) => Object.assign({}, window, {
                "columnIndex": at === 3 ? 1 : 0,
                "hidden": at === 1 || at === 2,
                "x": at === 3 ? 1 / 3 : 0,
                "offscreen": false,
                "urgent": at === 2
            }));
        const down = ids => ids.map(id => ({
                        "windowId": id,
                        "minimized": true
                    }));
        const nav = navigatorOf(map, {
            "minimized": down(["w0"])
        });
        const shown = () => tiles(nav).map(tile => tile.windowId);
        nav.select(3);
        compare(shown(), ["w1", "w3"]);
        verify(findChild(tiles(nav)[0], "window-map-tile-urgent").visible);
        verify(!tiles(nav)[0].description.includes("behind another tab"), tiles(nav)[0].description);
        compare([1, 2].map(i => rowOf(nav, i).description.includes("behind another tab")), [false, true]);
        compare(nav.pictureOf(map, [], nav.minimized, "").length, 2);
        // The cursor is on a minimized tab, which cannot be in front.
        nav.minimized = down(["w1"]);
        nav.select(1);
        compare(shown(), ["w0", "w3"]);
        nav.minimized = down(["w0", "w1", "w2"]);
        tryVerify(() => shown().length === 1);
        compare(shown(), ["w3"]);
    }
    // The owner tells about a floating window, also when the map has the window with no urgency.
    function test_aFloatingWindowKeepsItsDot() {
        const map = zones(["app|a", ""]);
        map.windows = map.windows.concat([
            {
                "id": "app|f",
                "windowId": "app|f",
                "title": "Title f",
                "appId": "editor",
                "zoneNumber": 0,
                "zoneIds": [],
                "urgent": false
            }
        ]);
        const nav = navigatorOf(map, {
            "floating": [
                {
                    "windowId": "f",
                    "title": "Title f",
                    "x": 0.2,
                    "y": 0.2,
                    "w": 0.3,
                    "h": 0.3,
                    "urgent": true
                }
            ]
        });
        const tile = tiles(nav).find(item => item.windowId === "app|f");
        verify(tile);
        verify(findChild(tile, "window-map-tile-urgent").visible);
        verify(tile.description.includes("needs attention"), tile.description);
    }
    // While the strip shows a different part, a frame shows the screen.
    function test_theFrameOfTheScreen() {
        const map = populate(6);
        map.windows = map.windows.map((window, i) => Object.assign({}, window, {
                "x": (i - 3) / 3,
                "offscreen": i < 3
            }));
        const nav = navigatorOf(map);
        const frame = findChild(nav, "window-map-screen");
        nav.select(3);
        verify(!frame.visible, "the strip shows the screen");
        nav.select(0);
        verify(frame.visible);
        fuzzyCompare(frame.x, frame.parent.width, 1);
        fuzzyCompare(frame.width, frame.parent.width, 1);
        map.mode = 0;
        verify(!frame.visible);
    }
    // The card of a drag has the name of the window, and it stays in the navigator.
    function test_theCardOfADrag() {
        const map = zones(["a", "b", ""]);
        const nav = navigatorOf(map);
        const [a, b, empty] = tiles(nav);
        const card = findChild(nav, "window-map-drag-card");
        const zone = tile => findChild(tile, "window-map-tile-zone");
        verify(!card.visible);
        compare([a, b, empty].map(tile => zone(tile).visible), [false, false, true]);
        const at = centerOf(b, nav);
        drag(nav, centerOf(a, nav), at, Qt.NoModifier);
        verify(card.visible);
        compare(card.text, "Title a");
        const target = b.mapToItem(nav, 0, 0);
        fuzzyCompare(card.x + card.width / 2, target.x + b.width / 2, 2);
        verify(card.y > at.y && card.y + card.height < target.y + b.height, "at the lower edge of the target");
        compare(findChild(b, "window-map-tile-window").opacity, 0.25);
        // Each zone shows its number, and the window is small.
        compare([a, b, empty].map(tile => zone(tile).visible), [true, true, true]);
        compare([a, b, empty].map(tile => zone(tile).label), ["1", "2", "3"]);
        compare([a, b, empty].map(tile => zone(tile).active), [false, true, false]);
        verify(findChild(a, "window-map-tile-window").scale < 1);
        mouseMove(nav, nav.width - 2, nav.height - 2, -1, Qt.LeftButton);
        verify(card.x + card.width <= nav.width && card.y + card.height <= nav.height);
        // Over another workspace, the owner shows the card.
        nav.dropDesktop = 2;
        verify(!card.visible && !zone(a).visible);
        nav.dropDesktop = -1;
        drop(nav, at, Qt.NoModifier);
        verify(!card.visible && !zone(a).visible);
    }
    // The bar of a long list is beside the list, and it takes no place from the picture.
    function test_theBarOfALongListIsBesideIt() {
        const nav = navigatorOf(populate(12));
        const list = findChild(nav, "windowTitles");
        waitForRendering(nav);
        verify(list.interactive);
        const bar = list.Basic.ScrollBar.vertical;
        verify(bar.visible);
        const at = list.mapFromItem(bar, 0, 0);
        compare(at.x, list.width);
        compare(at.y, 0);
        compare(bar.height, list.height);
        // The user scrolls the list, and a new title does not take it back to the selection.
        list.contentY = list.contentHeight - list.height;
        const map = nav.map;
        map.windows = map.windows.map(window => Object.assign({}, window, {
                "title": "New " + window.title
            }));
        wait(50);
        fuzzyCompare(list.contentY, list.contentHeight - list.height, 1);
    }
    // The list opens at its first row when the selected row is in view there, and a new window does
    // not take the list back to the selection.
    function test_theListStaysWhereItIs() {
        const map = populate(12);
        map.windows = map.windows.map((window, i) => Object.assign({}, window, {
                "focused": i === 1
            }));
        const nav = navigatorOf(map);
        const list = findChild(nav, "windowTitles");
        wait(50);
        compare(nav.selectedId, "w1");
        compare(list.contentY, list.originY);
        list.contentY = list.originY + 132;
        const top = list.itemAt(5, list.contentY + 10).text;
        map.windows = map.windows.concat([Object.assign({}, map.windows[0], {
                "id": "new",
                "windowId": "new",
                "title": "New",
                "focused": false
            })]);
        tryCompare(list, "count", 13);
        wait(50);
        compare(list.itemAt(5, list.contentY + 10).text, top);
    }
    // Five names fit beside a wide picture, so they have no bar. In a strip, the list has the height of
    // the picture and its buttons.
    function test_fiveNamesHaveNoBar() {
        const map = populate(5);
        map.aspect = 16 / 9;
        const nav = navigatorOf(map, {
            "width": 616
        });
        const list = findChild(nav, "windowTitles");
        const steps = findChild(nav, "window-map-steps");
        tryVerify(() => Math.abs(list.mapToItem(nav, 0, list.height).y - steps.mapToItem(nav, 0, steps.height).y) < 1);
        map.mode = 1;
        tryVerify(() => !steps.visible && list.height < 225);
        verify(!list.interactive);
    }
    // The map of a screen is one object for all workspaces.
    function test_aNewWorkspaceShowsItsScreen() {
        const map = populate(9);
        const nav = navigatorOf(map);
        nav.forceActiveFocus();
        keyClick(Qt.Key_End);
        const strip = findChild(nav, "windowStrip");
        tryVerify(() => strip.contentX > 20);
        map.windows = map.windows.map((window, i) => Object.assign({}, window, {
                "id": "other" + i,
                "windowId": "other" + i,
                "x": (i - 3) / 3,
                "focused": i === 4
            }));
        map.currentDesktop = 1;
        const first = tileOf(nav, "other3");
        tryVerify(() => Math.abs(first.mapToItem(strip, 0, 0).x - first.parent.x - 4) <= 1);
        tryCompare(nav, "selectedId", "other4");
    }
    // A "&" in a title is no key of the keyboard.
    function test_aTitleIsNoShortcut() {
        const map = populate(3);
        map.windows = map.windows.map((window, i) => Object.assign({}, window, {
                "title": i === 2 ? "R&D notes" : window.title
            }));
        const nav = navigatorOf(map);
        nav.forceActiveFocus();
        compare(tileOf(nav, "w2").Accessible.name, "R&D notes");
        keyClick(Qt.Key_D, Qt.AltModifier);
        wait(20);
        compare(map.activated, "");
        compare(nav.selectedId, "w0");
    }
    // The ring is keyboard focus: it shows after an arrow key, not when the navigator opens and not
    // after a click. Then the selection has the edge of the focused window.
    function test_theRingShowsOnlyAfterAnArrowKey() {
        const map = populate(3);
        const nav = navigatorOf(map);
        nav.forceActiveFocus();
        tryCompare(nav, "selectedIndex", 0);
        verify(!cursorOf(tileOf(nav, "w0")).visible, "no ring on open");
        const edge = findChild(tileOf(nav, "w0"), "window-map-tile-edge");
        verify(Qt.colorEqual(edge.border.color, Design.Theme.accent));
        compare(edge.border.width, Design.Metrics.focusWidth);
        mouseClick(rowOf(nav, 1));
        tryCompare(nav, "selectedIndex", 1);
        compare(map.activated, "w1");
        verify(!cursorOf(tileOf(nav, "w1")).visible, "no ring after a click");
        verify(nav.activeFocus, "a click gives the row no focus");
        verify(rowOf(nav, 1).highlighted);
        keyClick(Qt.Key_Right);
        const ring = cursorOf(tileOf(nav, "w2"));
        verify(ring.visible, "a ring after an arrow key");
        verify(Qt.colorEqual(ring.border.color, Design.Theme.focus));
        verify(!tileOf(nav, "w2").selected);
        verify(FocusChecks.ringInside(ring, findChild(nav, "windowStrip")), "the strip shows the whole ring");
        mouseClick(tileOf(nav, "w0"));
        tryCompare(nav, "selectedIndex", 0);
        compare(map.activated, "w0");
        verify(!cursorOf(tileOf(nav, "w0")).visible, "no ring after a click that follows an arrow key");
    }
    Component {
        id: otherFocusComponent
        TextInput {
            width: 40
            height: 20
        }
    }
    // The cursor ends when the navigator loses the focus. Tab is the keyboard, so it shows the cursor.
    function test_theCursorEndsWhenTheFocusLeaves() {
        const map = populate(3);
        const nav = navigatorOf(map);
        const other = createTemporaryObject(otherFocusComponent, testCase, {
            "activeFocusOnTab": true
        });
        nav.forceActiveFocus();
        keyClick(Qt.Key_Down);
        const ring = cursorOf(tileOf(nav, "w1"));
        verify(ring.visible);
        other.forceActiveFocus();
        verify(!ring.visible, "no ring without the focus");
        nav.forceActiveFocus();
        verify(!ring.visible, "no ring when the focus comes back");
        other.forceActiveFocus();
        keyClick(Qt.Key_Tab);
        verify(nav.activeFocus, "Tab reaches the navigator");
        verify(ring.visible, "the cursor shows its ring after Tab");
        keyClick(Qt.Key_Tab);
        verify(other.activeFocus, "the navigator is one Tab stop");
        verify(!FocusChecks.itemsUnder(findChild(nav, "windowTitles"), node => node.activeFocus).length, "a row is no Tab stop");
    }
    function test_theCursorStaysWhenItsWindowGoes() {
        const map = populate(4);
        const nav = navigatorOf(map);
        nav.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Down);
        tryCompare(nav, "selectedId", "w1");
        map.windows = map.windows.filter(w => w.windowId !== "w1");
        tryVerify(() => nav.selectedIndex >= 0 && nav.selectedId !== "w1");
        verify(cursorOf(tileOf(nav, nav.selectedId)).visible);
    }
    function focusOn(map, id) {
        map.windows = map.windows.map(window => Object.assign({}, window, {
                "focused": window.windowId === id
            }));
    }
    function test_theFirstSelectionGoesToTheFocusThatComesLater_data() {
        return [
            {
                "tag": "no selection of the user",
                "act": () => {},
                "expected": "w2"
            },
            {
                "tag": "the user selected a window",
                "act": nav => nav.select(1),
                "expected": "w1"
            },
            {
                "tag": "the user selected the first window",
                "act": nav => nav.select(0),
                "expected": "w0"
            },
            {
                "tag": "the user put the cursor on the first window",
                "act": nav => nav.forceActiveFocus(Qt.TabFocusReason),
                "expected": "w0"
            }
        ];
    }
    function test_theFirstSelectionGoesToTheFocusThatComesLater(data) {
        const map = populate(4);
        focusOn(map, "");
        const nav = navigatorOf(map);
        tryCompare(nav, "selectedId", "w0");
        data.act(nav);
        focusOn(map, "w2");
        tryCompare(nav, "selectedId", data.expected);
        // The selection does not follow a later change of the focus.
        focusOn(map, "w3");
        wait(50);
        compare(nav.selectedId, data.expected);
    }
    function test_aLateFocusLeavesTheStripWhereTheUserMovedIt() {
        const map = populate(9);
        focusOn(map, "");
        const nav = navigatorOf(map);
        const strip = findChild(nav, "windowStrip");
        tryCompare(nav, "selectedId", "w0");
        for (let i = 0; i < 30; ++i)
            mouseWheel(nav, 60, 60, 0, -120);
        const before = strip.contentX;
        verify(before > 20);
        focusOn(map, "w1");
        tryCompare(nav, "selectedId", "w1");
        fuzzyCompare(strip.contentX, before, 1);
    }
    // The user selected a window of the strip and did not move the strip.
    function test_aLateFocusComesIntoViewAfterTheSelectedWindowWent() {
        const map = populate(9);
        focusOn(map, "");
        const nav = navigatorOf(map);
        const strip = findChild(nav, "windowStrip");
        nav.select(7);
        map.windows = map.windows.filter(window => window.windowId !== "w7");
        tryCompare(nav, "selectedId", "w0");
        tryVerify(() => strip.contentX < 20);
        focusOn(map, "w8");
        tryCompare(nav, "selectedId", "w8");
        tryVerify(() => strip.contentX > 20);
    }
    // The keyboard cursor was on a window of the old workspace.
    function test_theCursorGoesToTheFocusOfTheNewWorkspace() {
        const map = populate(4);
        const nav = navigatorOf(map);
        nav.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Down);
        map.currentDesktop = 1;
        map.windows = map.windows.map((window, i) => Object.assign({}, window, {
                "id": "other" + i,
                "windowId": "other" + i,
                "focused": false
            }));
        tryCompare(nav, "selectedId", "other0");
        focusOn(map, "other2");
        tryCompare(nav, "selectedId", "other2");
        verify(cursorOf(tileOf(nav, "other2")).visible);
    }
    // A workspace change gives the windows first and their focus after that.
    function test_aNewWorkspaceSelectsTheFocusThatComesLater_data() {
        return [
            {
                "tag": "the windows come at once",
                "empty": false
            },
            {
                "tag": "the map is empty in between",
                "empty": true
            }
        ];
    }
    function test_aNewWorkspaceSelectsTheFocusThatComesLater(data) {
        const map = populate(4);
        const nav = navigatorOf(map);
        nav.select(1);
        const next = map.windows.map((window, i) => Object.assign({}, window, {
                "id": "other" + i,
                "windowId": "other" + i,
                "focused": false
            }));
        map.currentDesktop = 1;
        if (data.empty) {
            map.windows = [];
            tryCompare(nav, "selectedId", "");
        }
        map.windows = next;
        tryCompare(nav, "selectedId", "other0");
        focusOn(map, "other2");
        tryCompare(nav, "selectedId", "other2");
    }
    function test_selectionSurvivesRefreshAndRecoversFromClosedWindow() {
        const map = populate(10);
        const nav = navigatorOf(map, {
            "selectOnly": true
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
        const empty = FocusChecks.itemsUnder(nav, node => node.iconName === "window" && node.text === "No windows");
        verify(empty.length === 1 && empty[0].visible, "an empty workspace says so");
        verify(!findChild(nav, "window-map-steps").visible);
    }
    // The key hints are not on the screen, so a screen reader gets them.
    function test_aScreenReaderGetsTheNamesAndTheKeys() {
        const map = populate(3);
        map.windows = map.windows.map((window, i) => i === 1 ? Object.assign({}, window, {
                "urgent": true,
                "offscreen": true
            }) : window);
        const nav = navigatorOf(map);
        compare(nav.Accessible.role, Accessible.List);
        compare(nav.Accessible.name, "Windows");
        nav.select(1);
        compare(nav.Accessible.description, "Document 1, Editor, needs attention, off the screen, 2 of 3, The arrow keys select a window, and Enter gives it the focus");
        const tile = tileOf(nav, "w1");
        compare(tile.Accessible.name, "Document 1");
        compare(tile.Accessible.description, "Editor, needs attention, off the screen");
        verify(tile.Accessible.selected);
        compare(rowOf(nav, 1).description, "Editor, needs attention, off the screen");
        verify(tile.urgent);
        verify(!tileOf(nav, "w0").urgent);
        const placed = navigatorOf(zones(["a", ""]));
        const empty = tiles(placed).find(entry => entry.windowId === "");
        compare(empty.Accessible.name, "Zone 2, empty");
        compare(empty.Accessible.description, "Puts the selected window here");
    }
    function test_anEmptyZoneTakesTheSelectedWindow() {
        const map = zones(["a", "", "b"]);
        const nav = navigatorOf(map);
        tryCompare(nav, "selectedId", "a");
        const empty = tiles(nav).find(tile => tile.windowId === "");
        const frame = findChild(empty, "window-map-tile-zone");
        verify(frame.visible);
        compare(frame.label, "2");
        verify(!findChild(tileOf(nav, "a"), "window-map-tile-zone").visible);
        mouseClick(empty);
        compare(map.calls, [["place", "a", "zone-1"]]);
        compare(map.activated, "");
    }
    // The picture of a window can hide the cover, so the pointer has an edge too. It is inside the edge
    // of the selected window.
    function test_theTilesShowThePointer() {
        const nav = navigatorOf(zones(["a", "", "b"]));
        tryCompare(nav, "selectedId", "a");
        for (const id of ["a", "", "b"]) {
            const tile = tiles(nav).find(tile => tile.windowId === id);
            const cover = findChild(tile, "window-map-tile-hover");
            mouseMove(testCase, testCase.width - 1, testCase.height - 1);
            tryCompare(cover.border, "width", 0);
            mouseMove(tile, tile.width / 2, tile.height / 2);
            tryCompare(cover.border, "width", Design.Metrics.focusWidth);
            tryVerify(() => Qt.colorEqual(cover.color, Design.Theme.hover));
            compare(cover.x, id === "a" ? Design.Metrics.focusWidth : 0);
            compare(findChild(tile, "window-map-tile-edge").visible, id === "a");
        }
    }
    // The map does not know the selected window. An empty zone must not take the focused window then.
    function test_anEmptyZoneTakesNoOtherWindow() {
        const map = zones(["a", ""]);
        const nav = navigatorOf(map, {
            "minimized": [
                {
                    "windowId": "down",
                    "title": "Down",
                    "minimized": true
                }
            ]
        });
        nav.select(1);
        compare(nav.selectedId, "down");
        const zone = tiles(nav)[1];
        compare(zone.description, "");
        mouseClick(zone);
        tryCompare(zone, "hovered", true);
        verify(!findChild(zone, "window-map-tile-hover").shown, "a click does nothing here");
        compare(map.activated, "");
        compare(map.calls, []);
    }
    // A zone does not show a minimized window, also when the map knows it.
    function test_anEmptyZoneTakesNoMinimizedWindow() {
        const map = zones(["a", ""]);
        map.windows = map.windows.concat([
            {
                "id": "down",
                "windowId": "down",
                "title": "Down",
                "minimized": true,
                "x": 0,
                "y": 0,
                "w": 0,
                "h": 0
            }
        ]);
        const nav = navigatorOf(map);
        nav.select(nav.windows.findIndex(window => window.windowId === "down"));
        compare(nav.selectedId, "down");
        const zone = tiles(nav).find(tile => tile.windowId === "");
        compare(zone.description, "");
        mouseClick(zone);
        compare(map.calls, []);
        compare(map.activated, "");
    }
    // The small picture has the same window on top as the map.
    function test_theWindowOfTheCursorIsOnTopInThePicture() {
        const nav = navigatorOf(zones([]));
        const floating = ["a", "b", "c"].map((id, i) => ({
                    "windowId": id,
                    "title": id,
                    "x": i / 10,
                    "y": 0,
                    "w": 0.5,
                    "h": 0.5,
                    "focused": id === "a",
                    "floating": true
                }));
        const order = selected => nav.pictureOf(null, floating, [], selected).map(window => Math.round(window.x * 10));
        compare(order(""), [1, 2, 0]);
        compare(order("b"), [2, 0, 1]);
    }
    // A zone names one of its windows. The cursor shows the other ones too.
    function test_aZoneShowsTheWindowOfTheCursor() {
        const map = zones(["a", "b"]);
        map.windows = map.windows.concat([Object.assign({}, map.windows[1], {
                "id": "under",
                "windowId": "under",
                "title": "Under"
            })]);
        const nav = navigatorOf(map);
        nav.select(2);
        verify(tileOf(nav, "under") !== null && tileOf(nav, "b") === null);
        compare(nav.pictureOf(map, [], [], "under").map(window => window.focused), [false, true]);
        compare(tiles(nav).length, 2);
        nav.select(0);
        verify(tileOf(nav, "b") !== null && tileOf(nav, "under") === null);
    }
    function test_aDragMovesAWindowToAnotherPlace() {
        const map = zones(["a", "b", ""]);
        const nav = navigatorOf(map);
        const [a, b, empty] = tiles(nav);
        const at = centerOf(b, nav);
        drag(nav, centerOf(a, nav), at, Qt.NoModifier);
        compare(nav.draggedId, "a");
        verify(b.dropTarget && !a.dropTarget && !empty.dropTarget);
        verify(findChild(b, "window-map-tile-zone").visible);
        drop(nav, at, Qt.NoModifier);
        compare(map.calls, [["move", "zone-0", "zone-1"]]);
        compare(nav.draggedId, "");
        compare(map.activated, "", "a drag gives no focus");
        // On its own place, and outside of the picture.
        drag(nav, centerOf(a, nav), Qt.point(centerOf(a, nav).x + 30, 40), Qt.NoModifier);
        verify(!a.dropTarget);
        drop(nav, Qt.point(centerOf(a, nav).x + 30, 40), Qt.NoModifier);
        drag(nav, centerOf(a, nav), Qt.point(nav.width - 10, 10), Qt.NoModifier);
        drop(nav, Qt.point(nav.width - 10, 10), Qt.NoModifier);
        compare(map.calls.length, 1);
        // Escape ends the drag, and the release does nothing.
        nav.forceActiveFocus();
        drag(nav, centerOf(a, nav), at, Qt.NoModifier);
        verify(b.dropTarget);
        keyClick(Qt.Key_Escape);
        verify(!b.dropTarget);
        compare(nav.draggedId, "");
        drop(nav, at, Qt.NoModifier);
        compare(map.calls.length, 1);
    }
    // A drag has its own card, so no title of another window shows.
    function test_aDragShowsNoTooltip() {
        const map = zones(["a", "b"]);
        const nav = navigatorOf(map);
        const [a, b] = tiles(nav);
        verify(a.hasTip && b.hasTip);
        const to = centerOf(b, nav);
        drag(nav, centerOf(a, nav), to, Qt.NoModifier);
        verify(!a.hasTip && !b.hasTip);
        verify(a.zoneShown && b.zoneShown);
        // Outside of the picture, the windows show again.
        mouseMove(nav, nav.width - 10, 10, -1, Qt.LeftButton);
        verify(!a.zoneShown && !b.zoneShown);
        drop(nav, Qt.point(nav.width - 10, 10), Qt.NoModifier);
        verify(a.hasTip);
    }
    // The keys of a drag work wherever the focus was.
    function test_aDragTakesTheKeys() {
        const map = zones(["a", "b"]);
        const nav = navigatorOf(map);
        nav.focus = false;
        const [a, b] = tiles(nav);
        const to = centerOf(b, nav);
        drag(nav, centerOf(a, nav), to, Qt.NoModifier);
        verify(nav.activeFocus);
        keyClick(Qt.Key_Escape);
        compare(nav.draggedId, "");
        drop(nav, to, Qt.NoModifier);
        compare(map.calls, []);
    }
    // Another window that opens or closes leaves a drag and a pressed window alone.
    function test_aDragSurvivesAnotherWindow_data() {
        return [
            {
                "tag": "one more",
                "ids": ["a", "b", "c", "d"]
            },
            {
                "tag": "one less",
                "ids": ["a", "b", ""]
            }
        ];
    }
    function test_aDragSurvivesAnotherWindow(data) {
        const map = zones(["a", "b", "c", ""]);
        for (const fromList of [false, true]) {
            const nav = navigatorOf(map);
            const tile = tileOf(nav, "a");
            const source = fromList ? rowOf(nav, 0) : tile;
            let to = centerOf(tileOf(nav, "b"), nav);
            map.calls = [];
            drag(nav, centerOf(source, nav), to, Qt.NoModifier);
            const next = zones(data.ids);
            map.windows = next.windows;
            map.cells = next.cells;
            wait(20);
            compare(nav.draggedId, "a");
            compare(tileOf(nav, "a"), tile, "the tile stays");
            to = centerOf(tileOf(nav, "b"), nav);
            mouseMove(nav, to.x, to.y, -1, Qt.LeftButton);
            drop(nav, to, Qt.NoModifier);
            compare(map.calls, [["move", "zone-0", "zone-1"]]);
            nav.destroy();
            const first = zones(["a", "b", "c", ""]);
            map.windows = first.windows;
            map.cells = first.cells;
            wait(0);
        }
    }
    // The cells of a map are new before its windows are, or after them. The tiles of the two windows stay,
    // and so does a drag.
    function test_twoWindowsChangePlaces_data() {
        return [
            {
                "tag": "the cells first",
                "cellsFirst": true
            },
            {
                "tag": "the windows first",
                "cellsFirst": false
            },
            {
                "tag": "the cells first, with the zones",
                "cellsFirst": true,
                "zoneIds": true
            }
        ];
    }
    function test_twoWindowsChangePlaces(data) {
        const withZones = map => {
            if (data.zoneIds)
                map.windows = map.windows.map(window => Object.assign({}, window, {
                        "zoneIds": [map.cells[window.zoneNumber - 1].id]
                    }));
            return map;
        };
        for (const dragged of ["a", "b"]) {
            const map = withZones(zones(["a", "b", ""]));
            const nav = navigatorOf(map);
            compare(nav.selectedId, "a");
            const before = ["a", "b"].map(id => tileOf(nav, id));
            const to = centerOf(tileOf(nav, ""), nav);
            drag(nav, centerOf(tileOf(nav, dragged), nav), to, Qt.NoModifier);
            const next = withZones(zones(["b", "a", ""]));
            if (data.cellsFirst)
                map.cells = next.cells;
            map.windows = next.windows;
            map.cells = next.cells;
            compare(["a", "b"].map(id => tileOf(nav, id)), before);
            compare(nav.draggedId, dragged);
            wait(20);
            verify(tileOf(nav, "b").x < tileOf(nav, "a").x);
            compare(rowsOf(nav), ["b", "a"]);
            drop(nav, to, Qt.NoModifier);
            compare(map.calls, [["move", dragged === "a" ? "zone-1" : "zone-0", "zone-2"]]);
            nav.destroy();
            wait(0);
        }
    }
    function rowsOf(nav) {
        const list = findChild(nav, "windowTitles");
        return Array.from({
            "length": list.count
        }, (unused, at) => String(list.itemAtIndex(at)?.entry.windowId));
    }

    // Another window comes in front of the window of a drag, in its zone or in its column of tabs.
    function test_aDragSurvivesAWindowInFront() {
        const map = zones(["a", "b", ""]);
        const nav = navigatorOf(map);
        const to = centerOf(tileOf(nav, ""), nav);
        drag(nav, centerOf(tileOf(nav, "b"), nav), to, Qt.NoModifier);
        const next = zones(["a", "new", ""]);
        map.cells = next.cells;
        map.windows = next.windows.concat([map.windows[1]]);
        wait(20);
        compare(nav.draggedId, "b");
        drop(nav, to, Qt.NoModifier);
        compare(map.calls, [["place", "b", "zone-2"]]);
        nav.destroy();

        const strip = populate(3);
        const tabs = createTemporaryObject(navigatorComponent, testCase, {
            "map": strip
        });
        waitForRendering(tabs);
        const from = centerOf(tileOf(tabs, "w1"), tabs);
        drag(tabs, from, Qt.point(from.x + 20, from.y + 20), Qt.NoModifier);
        compare(tabs.draggedId, "w1");
        const tab = Object.assign({}, strip.windows[1], {
            "id": "w9",
            "windowId": "w9"
        });
        strip.windows = strip.windows.map(window => window.windowId === "w1" ? Object.assign({}, window, {
                "hidden": true
            }) : window).concat([tab]);
        wait(20);
        compare(tabs.draggedId, "w1");
        drop(tabs, from, Qt.NoModifier);
    }

    // The arrow keys and Enter wait until the drag ends.
    function test_theKeysWaitForTheDrag() {
        createTemporaryQmlObject("import QtQuick; Item { width: 1; height: 1; activeFocusOnTab: true }", testCase);
        const map = zones(["a", "b", ""]);
        const nav = navigatorOf(map);
        const to = centerOf(tileOf(nav, ""), nav);
        drag(nav, centerOf(tileOf(nav, "a"), nav), to, Qt.NoModifier);
        for (const key of [Qt.Key_Right, Qt.Key_End, Qt.Key_Return, Qt.Key_Tab, Qt.Key_Backtab]) {
            keyClick(key);
            verify(nav.activeFocus);
        }
        compare(nav.selectedId, "a");
        compare(map.activated, "");
        compare(nav.draggedId, "a");
        drop(nav, to, Qt.NoModifier);
        keyClick(Qt.Key_Right);
        compare(nav.selectedId, "b");
    }

    // A window fills two zones, and other windows are in front of it. It has a tile in both zones, and a
    // drag from one of them to the other one does nothing, as for a window in front. A real drag puts a
    // window in the one zone below the pointer, and so does a drag to a third zone.
    function test_aWindowBehindOthersInTwoZones() {
        const map = zones(["a", "b", ""]);
        const ids = map.cells.map(cell => cell.id);
        map.windows = map.windows.concat([Object.assign({}, map.windows[0], {
                "id": "under",
                "windowId": "under",
                "zoneIds": ids.slice(0, 2),
                "focused": false
            })]);
        const nav = navigatorOf(map);
        nav.select(2);
        const under = () => tiles(nav).filter(tile => tile.windowId === "under");
        const at = i => centerOf(tiles(nav)[i], nav);
        for (const [from, to] of [[0, 1], [1, 0]]) {
            const start = at(from), end = at(to);
            drag(nav, start, end, Qt.NoModifier);
            compare(nav.draggedId, "under");
            verify(tiles(nav).every(tile => !tile.dropTarget));
            drop(nav, end, Qt.NoModifier);
            compare(map.calls, []);
        }
        compare(under().length, 2);
        const end = at(2);
        drag(nav, at(1), end, Qt.NoModifier);
        drop(nav, end, Qt.NoModifier);
        compare(map.calls, [["place", "under", ids[2]]]);
    }

    // The window of a drag fills two zones, and the windows in front of it or behind it change. The drag
    // goes on from each of its two tiles.
    function test_aDragInTwoZonesSurvivesTheOtherWindows_data() {
        return [
            {
                "tag": "one opens in the second zone",
                "before": ["wide", "wide", ""],
                "after": ["wide", "new", ""]
            },
            {
                "tag": "one opens in the first zone",
                "before": ["wide", "wide", ""],
                "after": ["new", "wide", ""]
            },
            {
                "tag": "one closes in the first zone",
                "before": ["left", "right", ""],
                "after": ["wide", "right", ""]
            }
        ];
    }
    function test_aDragInTwoZonesSurvivesTheOtherWindows(data) {
        const withWide = ids => {
            const map = zones(ids);
            map.windows = map.windows.filter(window => window.windowId !== "wide").concat([Object.assign({}, map.cells[0], {
                    "id": "wide",
                    "windowId": "wide",
                    "zoneIds": ["zone-0", "zone-1"]
                })]);
            return map;
        };
        for (const from of [0, 1]) {
            const map = withWide(data.before);
            const nav = navigatorOf(map);
            nav.select(nav.windows.findIndex(window => window.windowId === "wide"));
            const to = centerOf(tiles(nav)[2], nav);
            drag(nav, centerOf(tiles(nav)[from], nav), to, Qt.NoModifier);
            compare(nav.draggedId, "wide");
            const next = withWide(data.after);
            map.cells = next.cells;
            map.windows = next.windows;
            wait(20);
            compare(nav.draggedId, "wide");
            verify(tileOf(nav, "").dropTarget);
            drop(nav, to, Qt.NoModifier);
            compare(map.calls, [["move", data.after[0] === "wide" ? "zone-0" : "zone-1", "zone-2"]]);
            nav.destroy();
            wait(0);
        }
    }

    // The panel scrolls while the pointer stays. The Shift key of the keyboard counts then.
    function test_aScrollKeepsTheShiftKey() {
        const panel = createTemporaryQmlObject("import QtQuick; Flickable { width: 680; height: 450; contentHeight: 900 }", testCase);
        const nav = navigatorOf(populate(3), {
            "viewport": panel
        });
        const to = centerOf(tileOf(nav, "w1"), nav);
        drag(nav, centerOf(tileOf(nav, "w0"), nav), to, Qt.NoModifier);
        keyPress(Qt.Key_Shift);
        verify(tileOf(nav, "w1").dropTarget);
        panel.contentY = 4;
        verify(tileOf(nav, "w1").dropTarget);
        keyRelease(Qt.Key_Shift);
        panel.contentY = 8;
        verify(!tileOf(nav, "w1").dropTarget);
        nav.cancelDrag();
        drop(nav, to, Qt.NoModifier);
    }

    // The list scrolls while a drag of one of its rows goes on.
    function test_aDragSurvivesTheScrollOfTheList() {
        const map = populate(40);
        const nav = navigatorOf(map);
        const titles = findChild(nav, "windowTitles");
        // The list always keeps its first row, because that is the current item.
        const from = centerOf(rowOf(nav, 1), nav), to = centerOf(tileOf(nav, "w0"), nav);
        drag(nav, from, to, Qt.NoModifier);
        compare(nav.draggedId, "w1");
        // In steps, as the wheel does.
        while (titles.contentY < titles.contentHeight - titles.height) {
            titles.contentY = Math.min(titles.contentY + 120, titles.contentHeight - titles.height);
            wait(5);
        }
        verify(titles.contentY > 700);
        compare(nav.draggedId, "w1");
        keyPress(Qt.Key_Shift);
        drop(nav, to, Qt.ShiftModifier);
        keyRelease(Qt.Key_Shift);
        compare(map.tabbedCalls.length, 1);
    }

    // A map that does not know the windows of its columns shows them, and lists none.
    function test_columnsWithNoWindowIds() {
        const map = populate(3);
        map.windows = map.windows.map(window => Object.assign({}, window, {
                "id": "column-" + window.columnIndex,
                "windowId": ""
            }));
        const nav = navigatorOf(map);
        compare(tiles(nav).length, 3);
        compare(nav.windows.length, 0);
        compare(findChild(nav, "windowTitles").count, 0);
        // A press asks the map for the column.
        mouseClick(tiles(nav)[1]);
        compare(map.activated, "column-1");
    }

    // More than one zone can name a window. Each zone has a tile of its own.
    function test_aWindowInTwoZones() {
        const nav = navigatorOf(zones(["a", "a", ""]));
        const both = tiles(nav).filter(tile => tile.windowId === "a");
        compare(both.length, 2);
        verify(both[0].x !== both[1].x);
    }
    function test_aWindowWithNoIdHasNoRow() {
        const map = zones(["a", ""]);
        const nav = navigatorOf(map, {
            "minimized": [
                {
                    "windowId": "",
                    "title": "x",
                    "minimized": true
                }
            ]
        });
        compare(rowsOf(nav), ["a"]);
    }

    // The text "Add as tab" is not on the icon of an app, and a tile outside of the strip draws nothing.
    function test_theIconGivesWay() {
        const map = populate(6);
        const nav = createTemporaryObject(navigatorComponent, testCase, {
            "map": map
        });
        waitForRendering(nav);
        const icon = id => findChild(tileOf(nav, id), "window-map-tile-icon");
        verify(icon("w1").visible);
        verify(!findChild(tileOf(nav, "w5"), "window-map-tile-window").visible);
        const to = centerOf(tileOf(nav, "w1"), nav);
        drag(nav, centerOf(tileOf(nav, "w0"), nav), to, Qt.ShiftModifier);
        verify(findChild(tileOf(nav, "w1"), "window-map-tile-tab").visible);
        verify(!icon("w1").visible);
        nav.cancelDrag();
        verify(icon("w1").visible);
        mouseRelease(nav, to.x, to.y);
    }

    // The windows change places between the press and the release. The release gives the focus to the
    // pressed window or to none, but never to the one that is below the pointer now.
    function test_aPressStaysWithItsWindow() {
        const map = zones(["a", "b"]);
        const nav = navigatorOf(map);
        const at = centerOf(tileOf(nav, "b"), nav);
        const row = centerOf(rowOf(nav, 1), nav);
        for (const point of [at, row]) {
            map.activated = "";
            const pressed = map.cells[1].windowId;
            mousePress(nav, point.x, point.y);
            const next = zones(map.cells[0].windowId === "a" ? ["b", "a"] : ["a", "b"]);
            map.windows = next.windows;
            map.cells = next.cells;
            wait(20);
            waitForRendering(nav);
            mouseRelease(nav, point.x, point.y);
            verify(["", pressed].includes(map.activated), map.activated + " got the focus");
        }
    }
    // A zone has more windows than the one that its cell names, and a window can fill two zones.
    function test_aDragInItsOwnZoneDoesNothing() {
        const map = zones(["a", "b", ""]);
        map.windows = map.windows.concat([Object.assign({}, map.windows[1], {
                "id": "under",
                "windowId": "under"
            })]);
        const nav = navigatorOf(map);
        nav.select(2);
        compare(nav.selectedId, "under");
        const under = tileOf(nav, "under");
        const from = centerOf(under, nav);
        const near = Qt.point(from.x + 40, from.y);
        drag(nav, from, near, Qt.NoModifier);
        compare(nav.draggedId, "under");
        verify(!under.dropTarget);
        drop(nav, near, Qt.NoModifier);
        compare(map.calls, []);
        // Its cell names the other window, so the two do not change places with the target.
        const to = centerOf(tiles(nav)[2], nav);
        drag(nav, from, to, Qt.NoModifier);
        drop(nav, to, Qt.NoModifier);
        compare(map.calls, [["place", "under", "zone-2"]]);

        const wide = zones(["a", "a", ""]);
        const other = navigatorOf(wide);
        compare(tiles(other).map(tile => tile.windowId), ["a", "a", ""]);
        compare(other.windows.length, 1);
        const second = centerOf(tiles(other)[1], other);
        drag(other, centerOf(tiles(other)[0], other), second, Qt.NoModifier);
        drop(other, second, Qt.NoModifier);
        compare(wide.calls, []);
    }
    // A tile layout swaps two windows, and it takes no window that is in none of its places.
    function test_aLooseWindowGetsNoTile() {
        const map = zones(["a", "b"]);
        map.mode = 1;
        map.cells = map.cells.map(cell => Object.assign({}, cell, {
                "zoneNumber": 0
            }));
        map.windows = map.cells.concat([
            {
                "id": "loose",
                "windowId": "loose",
                "title": "Loose",
                "w": 0
            }
        ]);
        const nav = navigatorOf(map);
        const to = centerOf(tiles(nav)[1], nav);
        drag(nav, centerOf(rowOf(nav, 2), nav), to, Qt.NoModifier);
        compare(nav.draggedId, "loose");
        verify(!tiles(nav)[1].dropTarget);
        drop(nav, to, Qt.NoModifier);
        compare(map.calls, []);
    }
    // The drag ends at once when the picture shows something else, also when the window stays.
    function test_aDragEndsWithItsPicture_data() {
        return ["the workspace", "the map", "the mode", "it hides"].map(tag => ({
                    "tag": tag
                }));
    }
    function test_aDragEndsWithItsPicture(data) {
        const map = zones(["a", "b"]);
        const nav = navigatorOf(map);
        const to = centerOf(tiles(nav)[1], nav);
        drag(nav, centerOf(tiles(nav)[0], nav), to, Qt.NoModifier);
        compare(nav.draggedId, "a");
        let next = map;
        if (data.tag === "the workspace") {
            map.currentDesktop = 1;
        } else if (data.tag === "the map") {
            next = createTemporaryObject(mapComponent, testCase, {
                "mode": 0,
                "windows": map.windows,
                "cells": map.cells
            });
            nav.map = next;
        } else if (data.tag === "the mode") {
            map.mode = 2;
        } else {
            nav.visible = false;
        }
        compare(nav.draggedId, "");
        nav.visible = true;
        mouseMove(nav, to.x - 5, to.y, -1, Qt.LeftButton);
        drop(nav, to, Qt.NoModifier);
        compare(map.calls.concat(next.calls), []);
    }
    Component {
        id: thiefComponent
        DragHandler {
            target: null
            dragThreshold: 90
            grabPermissions: PointerHandler.CanTakeOverFromAnything
        }
    }
    // Another handler takes the pointer. The later release is not the one of this drag.
    function test_aDragThatLosesThePointerMovesNothing() {
        const map = zones(["a", "b"]);
        const nav = navigatorOf(map);
        const thief = createTemporaryObject(thiefComponent, nav, {
            "parent": nav
        });
        const from = centerOf(tiles(nav)[0], nav), to = centerOf(tiles(nav)[1], nav);
        drag(nav, from, Qt.point(from.x + 60, from.y), Qt.NoModifier);
        compare(nav.draggedId, "a");
        for (let x = from.x + 70; !thief.active && x < to.x; x += 10)
            mouseMove(nav, x, from.y, -1, Qt.LeftButton);
        verify(thief.active);
        tryCompare(nav, "draggedId", "");
        drop(nav, to, Qt.NoModifier);
        compare(map.calls, []);
    }
    // A finger moves a strip and not a window. In zones, a finger moves a window.
    function test_aFinger() {
        const strips = populate(9);
        const nav = navigatorOf(strips);
        const strip = findChild(nav, "windowStrip");
        const swipe = (item, from, by) => {
            const touch = touchEvent(item);
            touch.press(1, item, from.x, from.y).commit();
            for (let i = 1; i <= 10; ++i) {
                touch.move(1, item, from.x + by * i / 10, from.y).commit();
                wait(5);
            }
            return touch;
        };
        const at = centerOf(tiles(nav)[1], nav);
        const touch = swipe(nav, at, -120);
        compare(nav.draggedId, "");
        verify(strip.contentX > 20, "the strip is at " + strip.contentX);
        touch.release(1, nav, at.x - 120, at.y).commit();
        tryCompare(strip, "moving", false);
        const moved = strip.contentX;
        strips.windows = strips.windows.map(window => Object.assign({}, window));
        wait(50);
        fuzzyCompare(strip.contentX, moved, 1, "the strip stays where the finger put it");
        nav.destroy();
        wait(0);

        const map = zones(["a", "b"]);
        const snapping = navigatorOf(map);
        const from = centerOf(tiles(snapping)[0], snapping), to = centerOf(tiles(snapping)[1], snapping);
        const drags = swipe(snapping, from, to.x - from.x);
        compare(snapping.draggedId, "a");
        drags.release(1, snapping, to.x, to.y).commit();
        compare(map.calls, [["move", "zone-0", "zone-1"]]);
    }
    // The keys work after the buttons of the strip, also when a button goes off at the end.
    function test_theKeysWorkAfterTheButtons() {
        const map = populate(3);
        const nav = navigatorOf(map);
        nav.forceActiveFocus();
        const next = findChild(nav, "window-map-next");
        mouseClick(next);
        mouseClick(next);
        compare(nav.selectedId, "w2");
        verify(!next.enabled && nav.activeFocus);
        keyClick(Qt.Key_Left);
        compare(nav.selectedId, "w1");
    }
    // The strip has no place for a window that floats, so the list says it.
    function test_aFloatingWindowOfAStripIsOnlyInTheList() {
        const nav = navigatorOf(populate(3), {
            "floating": [
                {
                    "windowId": "notes",
                    "title": "Notes",
                    "appId": "org.example.notes",
                    "x": 0.1,
                    "y": 0.1,
                    "w": 0.4,
                    "h": 0.4,
                    "floating": true
                }
            ]
        });
        compare(tiles(nav).length, 3);
        compare(rowOf(nav, 3).description, "Notes, floating");
    }
    // Only a release moves the window. The drag also ends when the window closes or has no place.
    function test_aDragThatLosesItsWindowMovesNothing_data() {
        return [
            {
                "tag": "it closes",
                "ids": ["", "b"],
                "minimized": []
            },
            {
                "tag": "it is minimized",
                "ids": ["a", "b"],
                "minimized": [
                    {
                        "windowId": "a",
                        "minimized": true
                    }
                ]
            }
        ];
    }
    function test_aDragThatLosesItsWindowMovesNothing(data) {
        const map = zones(["a", "b"]);
        const nav = navigatorOf(map);
        const [a, b] = tiles(nav);
        const to = centerOf(b, nav);
        drag(nav, centerOf(a, nav), to, Qt.NoModifier);
        verify(b.dropTarget);
        const next = zones(data.ids);
        map.windows = next.windows;
        map.cells = next.cells;
        nav.minimized = data.minimized;
        mouseMove(nav, to.x + 4, to.y, -1, Qt.LeftButton);
        tryCompare(nav, "draggedId", "");
        verify(!b.dropTarget && !b.zoneShown);
        drop(nav, to, Qt.NoModifier);
        compare(map.calls, []);
    }
    // The zone of a minimized window looks empty, so the two windows do not change places.
    function test_aDragToTheZoneOfAMinimizedWindow() {
        const map = zones(["a", "b"]);
        const nav = navigatorOf(map, {
            "minimized": [
                {
                    "windowId": "b",
                    "minimized": true
                }
            ]
        });
        const [a, b] = tiles(nav);
        const to = centerOf(b, nav);
        drag(nav, centerOf(a, nav), to, Qt.NoModifier);
        drop(nav, to, Qt.NoModifier);
        compare(map.calls, [["place", "a", "zone-1"]]);
    }
    // A window in no zone is in the list, and a drag from there puts it in a zone.
    function test_aDragFromTheListPutsAWindowInAZone() {
        const map = zones(["a", ""]);
        map.windows = map.windows.concat([
            {
                "id": "loose",
                "windowId": "loose",
                "title": "Loose",
                "zoneNumber": 0,
                "x": 0,
                "y": 0,
                "w": 0,
                "h": 0
            }
        ]);
        const nav = navigatorOf(map);
        compare(tiles(nav).length, 2);
        const to = centerOf(tiles(nav)[1], nav);
        drag(nav, centerOf(rowOf(nav, 1), nav), to, Qt.NoModifier);
        compare(nav.draggedId, "loose");
        drop(nav, to, Qt.NoModifier);
        compare(map.calls, [["place", "loose", "zone-1"]]);
    }
    function test_aDragMovesAWindowToAWorkspace() {
        const map = zones(["a", "b"]);
        const nav = navigatorOf(map);
        const from = centerOf(tiles(nav)[0], nav), to = centerOf(tiles(nav)[1], nav);
        drag(nav, from, to, Qt.NoModifier);
        fuzzyCompare(nav.dragPoint.x, to.x, 0.5);
        fuzzyCompare(nav.dragPoint.y, to.y, 0.5);
        // The owner knows the workspaces.
        nav.dropDesktop = 2;
        verify(!tiles(nav)[1].dropTarget);
        drop(nav, to, Qt.NoModifier);
        compare(map.calls, [["desktop", "a", 2]]);
        // The workspace that shows already has the window.
        nav.dropDesktop = -1;
        drag(nav, from, to, Qt.NoModifier);
        nav.dropDesktop = map.currentDesktop;
        drop(nav, to, Qt.NoModifier);
        compare(map.calls.length, 1);
    }
    function test_aShiftDragMakesATab() {
        const map = populate(3);
        const nav = navigatorOf(map);
        const [a, b] = tiles(nav);
        const from = centerOf(a, nav), to = centerOf(b, nav);
        drag(nav, from, to, Qt.ShiftModifier);
        verify(b.dropTarget && !a.dropTarget);
        const chip = findChild(b, "window-map-tile-tab");
        verify(chip.visible && !findChild(a, "window-map-tile-tab").visible);
        verify(chip.width * chip.scale <= b.width);
        compare(findChild(b, "window-map-tile-zone").label, "");
        drop(nav, to, Qt.ShiftModifier);
        compare(map.tabbedCalls, [
            {
                "from": "w0",
                "to": "w1"
            }
        ]);
        verify(!b.dropTarget);
        // Without Shift, and after the key goes up, a drag makes no tab.
        drag(nav, from, to, Qt.NoModifier);
        verify(!b.dropTarget);
        drop(nav, to, Qt.NoModifier);
        nav.forceActiveFocus();
        drag(nav, from, to, Qt.ShiftModifier);
        verify(b.dropTarget);
        keyRelease(Qt.Key_Shift);
        verify(!b.dropTarget);
        keyPress(Qt.Key_Shift);
        verify(b.dropTarget);
        keyRelease(Qt.Key_Shift);
        drop(nav, to, Qt.NoModifier);
        // Escape, and a drop on its own window.
        drag(nav, from, to, Qt.ShiftModifier);
        keyClick(Qt.Key_Escape);
        drop(nav, to, Qt.ShiftModifier);
        drag(nav, from, Qt.point(from.x + 5, from.y), Qt.ShiftModifier);
        verify(!a.dropTarget);
        drop(nav, Qt.point(from.x + 5, from.y), Qt.ShiftModifier);
        compare(map.tabbedCalls.length, 1);
    }
    // The windows of one column, and a window that is in no column.
    function test_aShiftDragNeedsAnotherColumn() {
        const map = populate(3);
        map.windows = map.windows.map((window, i) => Object.assign({}, window, {
                "columnIndex": [0, 0, -1][i]
            }));
        const nav = navigatorOf(map);
        const [a, b, loose] = tiles(nav);
        for (const target of [b, loose]) {
            const to = centerOf(target, nav);
            drag(nav, centerOf(a, nav), to, Qt.ShiftModifier);
            verify(!target.dropTarget);
            drop(nav, to, Qt.ShiftModifier);
        }
        compare(map.tabbedCalls.length, 0);
    }
    // The windows that float have their positions from the owner.
    function test_theWindowsThatFloatAreOnThePicture() {
        const floating = (id, x) => ({
                    "windowId": id,
                    "title": "Float " + id,
                    "appId": "org.example.notes",
                    "x": x,
                    "y": 0.2,
                    "w": 0.4,
                    "h": 0.5,
                    "focused": false,
                    "floating": true
                });
        // With no placement, the map has no windows.
        const off = createTemporaryObject(mapComponent, testCase, {
            "mode": -1
        });
        const nav = navigatorOf(off, {
            "floating": [floating("one", 0.1), floating("two", 0.3)]
        });
        compare(nav.windows.length, 2);
        compare(tiles(nav).map(tile => tile.windowId), ["one", "two"]);
        const strip = findChild(nav, "windowStrip");
        const screen = tileOf(nav, "two").parent;
        fuzzyCompare(tileOf(nav, "two").mapToItem(strip, 0, 0).x, screen.x + 0.3 * screen.width + 4, 1);
        let requested = "", activated = "";
        nav.windowRequested.connect(id => requested = id);
        nav.activated.connect(id => activated = id);
        mouseClick(rowOf(nav, 1));
        compare(requested, "two");
        compare(activated, "two");
        compare(off.activated, "", "the map does not know the window");
        // In snapping, the map has the window with its full id and no position.
        const map = zones(["a", ""]);
        map.windows = map.windows.concat([
            {
                "id": "notes|one",
                "windowId": "notes|one",
                "title": "Notes",
                "w": 0
            }
        ]);
        const snapping = navigatorOf(map, {
            "floating": [floating("one", 0.1)]
        });
        compare(snapping.windows.length, 2);
        compare(tiles(snapping).length, 3);
        mouseClick(rowOf(snapping, 1));
        compare(map.activated, "notes|one");
        verify(tileOf(snapping, "notes|one").selected);
    }
    // The picture of a workspace shows all columns of a strip, and the zones that have a window.
    function test_aSmallPictureShowsTheWholeStrip() {
        const map = populate(6);
        const nav = navigatorOf(map);
        const strip = nav.pictureOf(map, [], [], "w4");
        compare(strip.length, 6);
        fuzzyCompare(strip[5].x + strip[5].w, 1, 0.001);
        fuzzyCompare(strip[0].w, 1 / 6, 0.001);
        compare(strip.map(window => window.focused), [false, false, false, false, true, false]);
        compare(strip[0].source, "editor");
        compare(nav.pictureOf(zones(["a", "", "b"]), [], [], "").map(window => window.focused), [false, false]);
        compare(nav.pictureOf(null, null, null, ""), []);
    }
    function test_theLivePicturesAreOnlyForTheWindowsInView() {
        const map = populate(12);
        const nav = navigatorOf(map);
        const picture = id => findChild(tileOf(nav, id), "window-map-tile-thumbnail");
        verify(picture("w0").active);
        verify(!picture("w11").active);
        nav.select(11);
        verify(picture("w11").active);
        verify(!picture("w0").active);
        nav.livePreviews = false;
        verify(!picture("w11").active);
    }
    function test_aNarrowNavigatorHasTheListBelowThePicture() {
        const map = populate(8);
        const nav = navigatorOf(map, {
            "width": 360
        });
        const titles = findChild(nav, "windowTitles");
        const picture = findChild(nav, "window-map-picture");
        const top = item => item.mapToItem(nav, 0, 0).y;
        verify(top(titles) > top(picture) + picture.height);
        compare(titles.width, 360);
        compare(titles.height, 5 * Design.Metrics.listRowHeight);
        verify(top(titles) + titles.height <= nav.implicitHeight);
    }
    // The picture has the shape of the screen, also of one that stands on its side.
    function test_thePictureHasTheShapeOfTheScreen_data() {
        return [
            {
                "tag": "16:10",
                "aspect": 1.6,
                "fills": true
            },
            {
                "tag": "16:9",
                "aspect": 16 / 9,
                "fills": true
            },
            {
                "tag": "portrait",
                "aspect": 9 / 16
            },
            {
                "tag": "very wide",
                "aspect": 32 / 9
            }
        ];
    }
    function test_thePictureHasTheShapeOfTheScreen(data) {
        const map = zones(["a"]);
        map.aspect = data.aspect;
        const nav = navigatorOf(map);
        const tile = tileOf(nav, "a");
        const ratio = (tile.width + 8) / (tile.height + 8);
        verify(Math.abs(ratio / data.aspect - 1) < 0.05, "the picture has the ratio " + ratio);
        const picture = findChild(nav, "window-map-picture");
        verify(picture.height >= 150);
        // The window has the same distance from each edge of the card.
        const at = tile.mapToItem(picture, 0, 0);
        const edges = [at.x, at.y, picture.width - at.x - tile.width, picture.height - at.y - tile.height];
        if (data.fills)
            verify(edges.every(edge => Math.abs(edge - 10) <= 1), "the edges are " + edges);
    }

    Component {
        id: customModeMapComponent
        QtObject {
            property int mode: -1
            property string modeId: "monocle"
            property var lens: null
            property real aspect: 16 / 9
            property int overflowLeft: 0
            property int overflowRight: 0
            property int stripExtentPx: 0
            property int currentDesktop: 0
            property var calls: []
            property var windows: [
                {
                    "id": "w-1",
                    "windowId": "w-1",
                    "title": "Alpha",
                    "appId": "term",
                    "occupied": true,
                    "focused": true,
                    "t": 0.25,
                    "x": 0,
                    "y": 0,
                    "w": 0.5,
                    "h": 1
                },
                {
                    "id": "w-2",
                    "windowId": "w-2",
                    "title": "Beta",
                    "appId": "editor",
                    "occupied": true,
                    "focused": false,
                    "t": 0.75,
                    "x": 0.5,
                    "y": 0,
                    "w": 0.5,
                    "h": 1
                }
            ]
            property var cells: windows
            signal changed
            function activate(id) {
                calls = calls.concat([["activate", id]]);
            }
            function activateNavigationWindow(id) {
                calls = calls.concat([["activate", id]]);
            }
            function moveCell(fromId, toId) {
                calls = calls.concat([["move", fromId, toId]]);
            }
            function placeNavigationWindowInZone(id, zone) {
                calls = calls.concat([["place", id, zone]]);
            }
        }
    }

    function test_fourthModeRendersCellsAndSwapsThroughWindowPlaces() {
        const map = createTemporaryObject(customModeMapComponent, testCase);
        const nav = navigatorOf(map);
        compare(nav.scrolling, false);
        compare(nav.windows.length, 2);
        compare(nav._places.length, 2);
        const target = nav._layout.dropAt("w-1", 0.75, 0.5, false);
        compare(target.kind, "cell");
        compare(target.id, "w-2");
        nav._layout.drop("w-1", target);
        compare(map.calls, [["move", "w-1", "w-2"]]);
    }
}
