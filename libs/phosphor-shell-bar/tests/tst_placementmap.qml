// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Keyboard navigation tests for Phosphor.Bar.PlacementMap.
// Arrows, Home, End, and Enter match WorkspaceNavigator.
// Selection clamps at the ends and reconciles on model updates.
// Enter activates the selected cell without expanding the bar pane.

import QtQuick
import QtQuick.Controls
import QtTest
import Phosphor.Bar
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets
import "../../../tests/qml/FocusChecks.js" as FocusChecks

TestCase {
    id: testCase

    name: "BarPlacementMap"
    when: windowShown
    visible: true
    width: 360
    height: 120

    Component {
        id: fakeMapComponent

        QtObject {
            property int mode: 0
            property real aspect: 16 / 9
            property var cells: []
            property var lens: null
            property int overflowLeft: 0
            property int overflowRight: 0
            property int stripExtentPx: 0
            property int desktopCount: 2
            property int currentDesktop: 0
            property bool urgent: false
            property var activatedCells: []
            property var movedCalls: []
            property var tabbedCalls: []
            property var dropProxyRegistrations: []
            property int dropProxyUnregisters: 0
            signal changed

            function activate(id) {
                activatedCells = activatedCells.concat([id]);
            }

            function moveCell(fromId, toId) {
                movedCalls = movedCalls.concat([
                    {
                        "from": fromId,
                        "to": toId
                    }
                ]);
            }

            function tabCell(fromId, toId) {
                tabbedCalls = tabbedCalls.concat([
                    {
                        "from": fromId,
                        "to": toId
                    }
                ]);
            }

            function toggleFloat(id) {
            }

            function registerDropProxy(rect, cellRects) {
                dropProxyRegistrations = dropProxyRegistrations.concat([
                    {
                        "mode": mode,
                        "rect": rect,
                        "cells": cellRects
                    }
                ]);
            }

            function unregisterDropProxy() {
                dropProxyUnregisters += 1;
            }

            function scrollView(delta) {
            }

            function scrollViewByPx(px) {
            }

            function switchDesktop(index) {
            }
        }
    }

    Component {
        id: widgetComponent

        PlacementMap {}
    }

    function sampleCells() {
        return [
            {
                "id": "z1",
                "x": 0,
                "y": 0,
                "w": 1 / 3,
                "h": 1,
                "t": 0.1,
                "occupied": true,
                "focused": false,
                "urgent": false,
                "label": "1",
                "title": "Editor",
                "windowId": "win-1"
            },
            {
                "id": "z2",
                "x": 1 / 3,
                "y": 0,
                "w": 1 / 3,
                "h": 1,
                "t": 0.5,
                "occupied": true,
                "focused": true,
                "urgent": false,
                "label": "2",
                "title": "Browser",
                "windowId": "win-2"
            },
            {
                "id": "z3",
                "x": 2 / 3,
                "y": 0,
                "w": 1 / 3,
                "h": 1,
                "t": 0.9,
                "occupied": false,
                "focused": false,
                "urgent": false,
                "label": "3",
                "title": "",
                "windowId": ""
            }
        ];
    }

    function test_arrowsHomeEndClampAndEnterActivatesSelectedCell() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "cells": sampleCells()
        });
        const widget = createTemporaryObject(widgetComponent, testCase, {
            "map": map
        });
        waitForRendering(widget);

        verify(widget.activeFocusOnTab);
        compare(widget.selectedId, "z2", "initial selection reconciles to the focused cell");
        compare(widget.selectedIndex, 1);

        let expandedCount = 0;
        let widgetActivatedCount = 0;
        let cellActivatedIds = [];
        widget.expandRequested.connect(() => expandedCount += 1);
        widget.activated.connect(() => widgetActivatedCount += 1);
        widget.cellActivated.connect(id => cellActivatedIds.push(id));

        widget.forceActiveFocus();
        verify(widget.activeFocus);
        verify(widget.Accessible.name.indexOf("Browser") >= 0);

        // Right / Down advance and clamp at the end (no wrap).
        keyClick(Qt.Key_Right);
        compare(widget.selectedId, "z3");
        keyClick(Qt.Key_Right);
        compare(widget.selectedId, "z3", "Right clamps at the last cell");
        keyClick(Qt.Key_Down);
        compare(widget.selectedId, "z3", "Down clamps at the last cell");

        // Left / Up move backward and clamp at the start (no wrap).
        keyClick(Qt.Key_Left);
        compare(widget.selectedId, "z2");
        keyClick(Qt.Key_Up);
        compare(widget.selectedId, "z1");
        keyClick(Qt.Key_Left);
        compare(widget.selectedId, "z1", "Left clamps at the first cell");
        keyClick(Qt.Key_Up);
        compare(widget.selectedId, "z1", "Up clamps at the first cell");

        // End and Home jump to the bounds.
        keyClick(Qt.Key_End);
        compare(widget.selectedId, "z3");
        keyClick(Qt.Key_Home);
        compare(widget.selectedId, "z1");

        // Return and keypad Enter activate the selected cell without opening the pane.
        keyClick(Qt.Key_Return);
        compare(map.activatedCells, ["z1"]);
        compare(cellActivatedIds, ["z1"]);
        compare(expandedCount, 0);
        compare(widgetActivatedCount, 0);

        keyClick(Qt.Key_End);
        keyClick(Qt.Key_Enter);
        compare(map.activatedCells, ["z1", "z3"], "Enter activates an empty snapping zone");
        compare(cellActivatedIds, ["z1", "z3"]);
    }

    function test_reconcilesOnModelChangeAndEmptyMap() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "cells": sampleCells()
        });
        const widget = createTemporaryObject(widgetComponent, testCase, {
            "map": map
        });
        waitForRendering(widget);
        widget.forceActiveFocus();

        keyClick(Qt.Key_End);
        compare(widget.selectedId, "z3");

        // Removing the selected cell reconciles to the focused cell.
        map.cells = sampleCells().slice(0, 2);
        map.changed();
        compare(widget.selectedId, "z2");

        // Removing all cells clears selection and Enter becomes a no-op.
        map.cells = [];
        map.changed();
        compare(widget.selectedId, "");
        compare(widget.selectedIndex, -1);
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Home);
        keyClick(Qt.Key_End);
        keyClick(Qt.Key_Return);
        compare(map.activatedCells.length, 0);

        // Null map is also safe.
        widget.map = null;
        compare(widget.selectedId, "");
        keyClick(Qt.Key_Return);
        compare(map.activatedCells.length, 0);
    }

    // BAR-13: a change of the mode can come before its cells. The picture draws
    // the cells when they arrive, with no other event.
    function test_theCellsOfANewModeCanComeLate() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "mode": 1,
            "cells": sampleCells()
        });
        const widget = createTemporaryObject(widgetComponent, testCase, {
            "map": map
        });
        waitForRendering(widget);
        const mini = Array.from(widget.children).find(child => child.selectedCellId !== undefined);
        const drawn = () => Array.from(mini.children).filter(child => child.cellId && !child.retiring).map(child => child.cellId).sort();
        tryVerify(() => drawn().join() === "z1,z2,z3");
        map.mode = 2;
        map.cells = [];
        map.changed();
        tryVerify(() => drawn().length === 0);
        map.cells = sampleCells().slice(0, 2);
        map.changed();
        tryVerify(() => drawn().join() === "z1,z2");
        compare(widget.cells.length, 2);
    }

    function test_focusVisualsFollowActiveFocus() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "cells": sampleCells()
        });
        const widget = createTemporaryObject(widgetComponent, testCase, {
            "map": map
        });
        waitForRendering(widget);

        // Find the embedded PlacementMiniature child.
        let mini = null;
        for (let i = 0; i < widget.children.length; ++i) {
            if (widget.children[i].selectedCellId !== undefined) {
                mini = widget.children[i];
                break;
            }
        }
        verify(mini !== null);
        compare(mini.selectedCellId, "", "no cell focus ring when the widget is unfocused");

        widget.forceActiveFocus();
        compare(mini.selectedCellId, "z2");
        let cellZ1 = null;
        let cellZ2 = null;
        for (let i = 0; i < mini.children.length; ++i) {
            if (mini.children[i].cellId === "z1")
                cellZ1 = mini.children[i];
            else if (mini.children[i].cellId === "z2")
                cellZ2 = mini.children[i];
        }
        verify(cellZ1 !== null && cellZ2 !== null);
        verify(cellZ2.Accessible.focused);
        verify(!cellZ1.Accessible.focused);

        keyClick(Qt.Key_Left);
        compare(mini.selectedCellId, "z1");
        verify(cellZ1.Accessible.focused);
        verify(!cellZ2.Accessible.focused);

        // Moving focus elsewhere clears the miniature's keyboard highlight.
        testCase.forceActiveFocus();
        compare(mini.selectedCellId, "");
        verify(!cellZ1.Accessible.focused);
        verify(!cellZ2.Accessible.focused);
    }

    // The focused window shows on a cell of every hue: its edge is the text
    // role, which no window hue is, and not the focus role, which can be the
    // hue of a cell.
    // Each state of a cell shows on every hue, also when the hue is the focus
    // or the danger color: the focused window in the text role, the cursor
    // and the urgent edge each after an inset of the ground.
    function test_cellStatesShowOnEveryHue() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "cells": []
        });
        const widget = createTemporaryObject(widgetComponent, testCase, {
            "map": map
        });
        let mini = null;
        for (let i = 0; i < widget.children.length; ++i) {
            if (widget.children[i].selectedCellId !== undefined)
                mini = widget.children[i];
        }
        verify(mini !== null);
        // The ground of the cursor and of the urgent edge is the ground of
        // the chip.
        verify(Qt.colorEqual(mini.ground, Appearance.recess), "the ground is " + mini.ground);
        // The focus comes from the focus choice, through the bindings of
        // the shell: the test does not write the singleton.
        const sync = createTemporaryObject(syncComponent, testCase);
        verify(sync !== null);
        const savedStop = AppearanceStore.values.focusStop;
        const cellOf = (colorIndex, focused, urgent) => {
            map.cells = [
                {
                    "id": "w",
                    "x": 0,
                    "y": 0,
                    "w": 1,
                    "h": 1,
                    "t": 0.1,
                    "occupied": true,
                    "focused": focused,
                    "urgent": urgent,
                    "label": "1",
                    "title": "Editor",
                    "windowId": "win-1",
                    "colorIndex": colorIndex
                }
            ];
            map.changed();
            let cell = null;
            tryVerify(() => {
                for (let i = 0; i < mini.children.length; ++i) {
                    const c = mini.children[i];
                    if (c.cellId === "w" && c.focused === focused && c.urgent === urgent && c.colorIndex === colorIndex)
                        cell = c;
                }
                return cell !== null;
            });
            return cell;
        };
        const part = (cell, name) => {
            for (let i = 0; i < cell.children.length; ++i) {
                if (cell.children[i].objectName === name)
                    return cell.children[i];
            }
            return null;
        };
        // A copy: a color read from a property follows the property.
        const opaque = c => Qt.rgba(c.r, c.g, c.b, 1);
        const apart = (a, b) => Math.hypot(a.r - b.r, a.g - b.g, a.b - b.b);
        try {
            for (let colorIndex = 0; colorIndex < 4; ++colorIndex) {
                const plain = Qt.color(cellOf(colorIndex, false, false).border.color.toString());
                const focused = Qt.color(cellOf(colorIndex, true, false).border.color.toString());
                verify(apart(focused, plain) >= 0.25, "the focused edge of hue " + colorIndex + " is " + focused + ", the plain edge " + plain);

                const urgent = cellOf(colorIndex, false, true);
                verify(Qt.colorEqual(urgent.border.color, mini.ground), "the urgent cell of hue " + colorIndex + " starts with the ground");
                const danger = part(urgent, "cell-urgent");
                verify(danger !== null && danger.visible);
                verify(danger.x >= urgent.border.width, "the urgent edge of hue " + colorIndex + " is inside the ground edge");
                verify(Qt.colorEqual(opaque(danger.border.color), opaque(Appearance.danger)));
                verify(apart(mini.ground, Appearance.danger) >= 0.25);

                // The cursor, with the focus at each stop of the spectrum.
                mini.selectedCellId = "w";
                const cursorColors = [];
                for (let stop = 0; stop < 4; ++stop) {
                    verify(AppearanceStore.setValue("focusStop", stop));
                    const cell = cellOf(colorIndex, false, false);
                    const cursor = part(cell, "cell-cursor");
                    verify(cursor !== null && cursor.visible);
                    verify(Qt.colorEqual(cursor.border.color, Appearance.focus), "the cursor of hue " + colorIndex + " at stop " + stop);
                    cursorColors.push(Qt.color(cursor.border.color.toString()));
                    compare(cursor.border.width, 2);
                    compare(cell.border.width, 2);
                    verify(Qt.colorEqual(cell.border.color, mini.ground), "the cursor of hue " + colorIndex + " at stop " + stop + " starts with the ground");
                    verify(apart(mini.ground, Appearance.focus) >= 0.25);
                }
                // Each stop gives the cursor a color of its own: the focus
                // choice reaches the cursor.
                for (let a = 0; a < 4; ++a) {
                    for (let b = a + 1; b < 4; ++b)
                        verify(apart(cursorColors[a], cursorColors[b]) > 0.05, "the cursor of hue " + colorIndex + " is " + cursorColors[a] + " at stop " + a + " and at stop " + b);
                }
                // An urgent cursor cell: the urgent edge is inside the cursor.
                verify(AppearanceStore.setValue("focusStop", savedStop));
                const both = cellOf(colorIndex, false, true);
                const bothCursor = part(both, "cell-cursor");
                const bothDanger = part(both, "cell-urgent");
                verify(bothCursor.visible && bothDanger.visible);
                verify(bothDanger.x >= bothCursor.x + bothCursor.border.width, "the urgent edge of hue " + colorIndex + " is inside the cursor");
                mini.selectedCellId = "";
            }
        } finally {
            AppearanceStore.setValue("focusStop", savedStop);
        }
    }
    Component {
        id: syncComponent
        ThemeSync {}
    }
    Component {
        id: smallComponent
        PlacementMiniature {
            width: 24
            height: 7
            separatedCells: false
            ground: Appearance.recess
        }
    }
    // A cell under 8 px has no room for the ground and the cursor: its own
    // 2 px edge in the focus is the cursor.
    function test_aSmallCellShowsTheCursorOnItsEdge() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "cells": [
                {
                    "id": "w",
                    "x": 0,
                    "y": 0,
                    "w": 1,
                    "h": 1,
                    "t": 0.1,
                    "occupied": true,
                    "urgent": true,
                    "label": "1",
                    "title": "Editor",
                    "windowId": "win-1",
                    "colorIndex": 0
                }
            ]
        });
        const mini = createTemporaryObject(smallComponent, testCase, {
            "model": map,
            "selectedCellId": "w"
        });
        let cell = null;
        tryVerify(() => {
            for (let i = 0; i < mini.children.length; ++i) {
                if (mini.children[i].cellId === "w")
                    cell = mini.children[i];
            }
            return cell !== null;
        });
        const partOf = name => {
            for (let i = 0; i < cell.children.length; ++i) {
                if (cell.children[i].objectName === name)
                    return cell.children[i];
            }
            return null;
        };
        compare(cell.height, 7);
        compare(cell.border.width, 2);
        verify(Qt.colorEqual(cell.border.color, Appearance.focus), "the edge is " + cell.border.color);
        verify(!partOf("cell-cursor").visible);
        // The urgent edge starts inside the 2 px edge of the cursor.
        const urgent = partOf("cell-urgent");
        verify(urgent.visible, "a cell of 7 px shows the urgent edge");
        compare(urgent.x, 2);
        compare(urgent.y, 2);
        compare(urgent.width, cell.width - 4);
        compare(urgent.height, cell.height - 4);
        // A cell with no room for the urgent edge inside the cursor shows
        // the cursor alone.
        mini.height = 5;
        tryCompare(cell, "height", 5);
        verify(!urgent.visible, "a cell of 5 px has no room for the urgent edge");
        compare(cell.border.width, 2);
    }
    // The chip shows its focus with the focus ring outside it, and with no
    // border. A click does not give it focus, so it shows no ring.
    function test_theChipShowsFocusOnlyFromTheKeyboard() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "cells": sampleCells()
        });
        const chip = createTemporaryObject(widgetComponent, testCase, {
            "map": map
        });
        const ring = findChild(chip, "placement-focus-ring");
        verify(ring !== null);
        let mini = null;
        for (let i = 0; i < chip.children.length; ++i) {
            if (chip.children[i].selectedCellId !== undefined)
                mini = chip.children[i];
        }
        waitForRendering(chip);
        mouseClick(chip, chip.width - 2, chip.height / 2);
        verify(!chip.activeFocus, "a click gives the chip no focus");
        verify(!ring.visible);
        compare(mini.selectedCellId, "");
        chip.forceActiveFocus(Qt.TabFocusReason);
        verify(ring.visible);
        verify(ring.x < 0, "the ring is outside the chip");
        verify(mini.selectedCellId !== "");
        // The ground of the chip has no border in the focus color.
        verify(!Qt.colorEqual(ring.parent.border.color, Appearance.focus));
    }

    Component {
        id: paneMapComponent
        QtObject {
            property int mode: 0
            property int currentDesktop: 0
            property var lens: null
            property real aspect: 16 / 9
            property var menuModel: []
            property var windows: [0, 1, 2].map(i => ({
                        "id": "z" + i,
                        "windowId": "win-" + i,
                        "title": "Document " + i,
                        "appId": "org.kde.kate",
                        "occupied": true,
                        "colorIndex": i,
                        "x": i / 3,
                        "y": 0,
                        "w": 1 / 3,
                        "h": 1
                    }))
            property var cells: windows
            signal changed
            function refreshMenu() {
            }
            function setPlacementMode(mode) {
            }
            function applyMenuChoice(id) {
            }
            function activateNavigationWindow(id) {
            }
        }
    }
    Component {
        id: mapPaneComponent
        MapPane {}
    }
    // The pane clips its content. The ring of a title row reaches out by the
    // room of the ring, and shows whole in a wide and in a narrow pane.
    function test_theMapPaneShowsTheWholeRingOfATitleRow() {
        for (const width of [700, 480]) {
            const map = createTemporaryObject(paneMapComponent, testCase);
            const pane = createTemporaryObject(mapPaneComponent, testCase, {
                "map": map,
                "width": width,
                "height": 640
            });
            waitForRendering(pane);
            const view = findChild(pane, "map-pane-view");
            const titles = findChild(pane, "windowTitles");
            verify(view !== null && titles !== null);
            keyClick(Qt.Key_Down);
            tryVerify(() => titles.itemAtIndex(1) !== null && titles.itemAtIndex(1).cursor, 1000, "the cursor moves in a pane of " + width + " px");
            const ring = findChild(titles.itemAtIndex(1), "card-focus-ring");
            verify(ring.visible);
            verify(FocusChecks.ringInside(ring, view), "the ring of a title row is inside the clip of a pane of " + width + " px");
        }
    }

    Component {
        id: paneWorkspacesComponent
        QtObject {
            property var model: [0, 1, 2].map(i => ({
                        "name": "Desk " + i,
                        "workspaceId": "desk-" + i,
                        "isActive": i === 0
                    }))
            property string activeName: "Desk 0"
            function switchTo(id) {
            }
        }
    }
    // The menu rows and the desktop choices of the pane are in lists that
    // clip. Each list reaches one ring room past its rows, so the ring of a
    // row shows whole. The rows keep the places of the content.
    function test_theListsOfTheMapPaneShowTheWholeRingOfARow() {
        const map = createTemporaryObject(paneMapComponent, testCase, {
            "menuModel": [
                {
                    "kind": "mode",
                    "id": "snapping",
                    "name": "Snapping"
                },
                {
                    "kind": "mode",
                    "id": "tiling",
                    "name": "Tiling"
                }
            ]
        });
        const workspaces = createTemporaryObject(paneWorkspacesComponent, testCase);
        const pane = createTemporaryObject(mapPaneComponent, testCase, {
            "map": map,
            "workspaces": workspaces,
            "width": 480,
            "height": 640
        });
        waitForRendering(pane);
        const view = findChild(pane, "map-pane-view");
        const room = Design.Metrics.focusOffset;
        const desktops = findChild(pane, "map-pane-desktops");
        tryVerify(() => desktops.itemAtIndex(2) !== null);
        const choiceAt = i => findChild(desktops.itemAtIndex(i), "desktop-choice");
        for (const i of [0, 2]) {
            const choice = choiceAt(i);
            choice.forceActiveFocus(Qt.TabFocusReason);
            const ring = findChild(choice, "desktop-choice-focus-ring");
            verify(ring !== null && ring.visible, "a desktop choice shows keyboard focus");
            verify(FocusChecks.ringInside(ring, desktops), "the ring of desktop choice " + i + " is inside the clip");
        }
        fuzzyCompare(choiceAt(0).mapToItem(view, 0, 0).x, room, 0.5);
        const last = choiceAt(2);
        fuzzyCompare(last.mapToItem(view, 0, 0).x + last.width, view.width - room, 0.5);
        pane.menuFocused = true;
        const menu = findChild(pane, "map-pane-menu");
        tryVerify(() => menu.visible && menu.itemAtIndex(1) !== null);
        waitForRendering(pane);
        const rowAt = i => findChild(menu.itemAtIndex(i), "map-pane-menu-choice");
        for (const i of [0, 1]) {
            const row = rowAt(i);
            row.forceActiveFocus(Qt.TabFocusReason);
            const ring = findChild(row, "shell-button-focus-ring");
            verify(ring.visible);
            verify(FocusChecks.ringInside(ring, menu), "the ring of menu row " + i + " is inside the clip");
        }
        const first = rowAt(0).mapToItem(view, 0, 0);
        fuzzyCompare(first.x, room, 0.5);
        fuzzyCompare(rowAt(0).width, view.width - 2 * room, 0.5);
    }
    // The clips of the pane and of its menu reach one ring room past the
    // content. Their scroll bars keep their places at the edge of the
    // content.
    function test_theScrollBarsOfTheMapPaneKeepTheirPlaces() {
        const map = createTemporaryObject(paneMapComponent, testCase, {
            "menuModel": [
                {
                    "kind": "mode",
                    "id": "snapping",
                    "name": "Snapping"
                }
            ]
        });
        const workspaces = createTemporaryObject(paneWorkspacesComponent, testCase);
        const pane = createTemporaryObject(mapPaneComponent, testCase, {
            "map": map,
            "workspaces": workspaces,
            "width": 480,
            "height": 640
        });
        waitForRendering(pane);
        const room = Design.Metrics.focusOffset;
        const view = findChild(pane, "map-pane-view");
        const viewBar = view.ScrollBar.vertical;
        const v = viewBar.mapToItem(view, 0, 0);
        fuzzyCompare(v.x + viewBar.width, view.width - room, 0.5);
        fuzzyCompare(v.y, 0, 0.5);
        fuzzyCompare(viewBar.height, view.height, 0.5);
        pane.menuFocused = true;
        const menu = findChild(pane, "map-pane-menu");
        tryVerify(() => menu.visible);
        waitForRendering(pane);
        const menuBar = menu.ScrollBar.vertical;
        const m = menuBar.mapToItem(menu, 0, 0);
        fuzzyCompare(m.x + menuBar.width, menu.width - room, 0.5);
        fuzzyCompare(m.y, room, 0.5);
        fuzzyCompare(menuBar.height, menu.height - 2 * room, 0.5);
        verify(menuBar.visible);
        pane.menuFocused = false;
        verify(!menuBar.visible, "the bar of the menu goes with the menu");
    }
    // Tab leaves the navigator and comes back to it, and then its cursor
    // shows the ring: the window list is one Tab stop, not zero.
    function test_tabComesBackToTheNavigatorWithItsRing() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const workspaces = createTemporaryObject(paneWorkspacesComponent, testCase);
        const pane = createTemporaryObject(mapPaneComponent, testCase, {
            "map": map,
            "workspaces": workspaces,
            "width": 700,
            "height": 640
        });
        waitForRendering(pane);
        const navigator = findChild(pane, "map-pane-navigator");
        tryVerify(() => navigator.activeFocus);
        const titles = findChild(pane, "windowTitles");
        tryVerify(() => titles.itemAtIndex(0) !== null);
        verify(!findChild(titles.itemAtIndex(0), "card-focus-ring").visible, "no ring when the pane opens");
        keyClick(Qt.Key_Tab);
        verify(!navigator.activeFocus, "Tab leaves the navigator");
        let steps = 0;
        while (!navigator.activeFocus && steps < 30) {
            keyClick(Qt.Key_Tab);
            ++steps;
        }
        verify(navigator.activeFocus, "Tab comes back to the navigator");
        const selected = titles.itemAtIndex(navigator.selectedIndex);
        verify(findChild(selected, "card-focus-ring").visible, "the cursor shows its ring after Tab");
    }

    // A map in a picture of the bar leaves the drop area of the real bar alone.
    function test_aPreviewRegistersNoDropProxy() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "mode": 0,
            "cells": sampleCells()
        });
        const widget = widgetComponent.createObject(testCase, {
            "map": map,
            "preview": true
        });
        waitForRendering(widget);
        wait(300);
        widget.destroy();
        wait(50);
        compare(map.dropProxyRegistrations.length, 0);
        compare(map.dropProxyUnregisters, 0);
    }

    function test_dropProxyRegistersAcrossSnappingTilingAndScrolling() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "mode": 0,
            "cells": sampleCells()
        });
        const widget = createTemporaryObject(widgetComponent, testCase, {
            "map": map
        });
        waitForRendering(widget);
        tryVerify(() => map.dropProxyRegistrations.length >= 1, 1000);
        compare(map.dropProxyRegistrations[map.dropProxyRegistrations.length - 1].mode, 0);
        compare(map.dropProxyRegistrations[map.dropProxyRegistrations.length - 1].cells.length, 3);

        // Switching to Tiling re-registers with tile cell ids.
        const countBeforeTiling = map.dropProxyRegistrations.length;
        map.mode = 1;
        map.cells = sampleCells().slice(0, 2);
        map.changed();
        tryVerify(() => map.dropProxyRegistrations.length > countBeforeTiling, 1000);
        const tilingReg = map.dropProxyRegistrations[map.dropProxyRegistrations.length - 1];
        compare(tilingReg.mode, 1);
        compare(tilingReg.cells.length, 2);

        // Switching to Scrolling re-registers with column cell ids.
        const countBeforeScrolling = map.dropProxyRegistrations.length;
        map.mode = 2;
        map.cells = [
            {
                "id": "col-1",
                "x": 0,
                "y": 0,
                "w": 0.5,
                "h": 1,
                "t": 0.2,
                "occupied": true,
                "focused": true,
                "urgent": false,
                "label": "1",
                "title": "Term",
                "windowId": "col-1",
                "columnIndex": 0
            },
            {
                "id": "col-2",
                "x": 0.5,
                "y": 0,
                "w": 0.5,
                "h": 1,
                "t": 0.8,
                "occupied": true,
                "focused": false,
                "urgent": false,
                "label": "2",
                "title": "Docs",
                "windowId": "col-2",
                "columnIndex": 1
            }
        ];
        map.changed();
        tryVerify(() => map.dropProxyRegistrations.length > countBeforeScrolling, 1000);
        const scrollReg = map.dropProxyRegistrations[map.dropProxyRegistrations.length - 1];
        compare(scrollReg.mode, 2);
        compare(scrollReg.cells.length, 2);
        compare(scrollReg.cells[0].id, "col-1");
        compare(scrollReg.cells[1].id, "col-2");

        // Hiding the widget withdraws the drop proxy.
        const unregBeforeHide = map.dropProxyUnregisters;
        widget.visible = false;
        tryVerify(() => map.dropProxyUnregisters > unregBeforeHide, 1000);
    }

    function test_shiftDropScrollingColumnTabsAndPlainDropReorders() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "mode": 2,
            "cells": [
                {
                    "id": "col-1",
                    "x": 0,
                    "y": 0,
                    "w": 0.5,
                    "h": 1,
                    "t": 0.2,
                    "occupied": true,
                    "focused": true,
                    "urgent": false,
                    "label": "1",
                    "title": "Term",
                    "windowId": "col-1",
                    "columnIndex": 0
                },
                {
                    "id": "col-2",
                    "x": 0.5,
                    "y": 0,
                    "w": 0.5,
                    "h": 1,
                    "t": 0.8,
                    "occupied": true,
                    "focused": false,
                    "urgent": false,
                    "label": "2",
                    "title": "Docs",
                    "windowId": "col-2",
                    "columnIndex": 1
                }
            ]
        });
        const widget = createTemporaryObject(widgetComponent, testCase, {
            "map": map
        });
        waitForRendering(widget);

        let mini = null;
        for (let i = 0; i < widget.children.length; ++i) {
            if (widget.children[i].selectedCellId !== undefined) {
                mini = widget.children[i];
                break;
            }
        }
        verify(mini !== null);
        let cell1 = null;
        let cell2 = null;
        for (let i = 0; i < mini.children.length; ++i) {
            if (mini.children[i].cellId === "col-1")
                cell1 = mini.children[i];
            else if (mini.children[i].cellId === "col-2")
                cell2 = mini.children[i];
        }
        verify(cell1 !== null && cell2 !== null);
        tryVerify(() => cell1.scale >= 0.99 && cell2.scale >= 0.99, 2000);

        const p1 = mini.mapToItem(widget, mini.width * 0.25, mini.height * 0.5);
        const p2 = mini.mapToItem(widget, mini.width * 0.75, mini.height * 0.5);

        // Plain drag reorders via moveCell without tabbing.
        mousePress(widget, p1.x, p1.y, Qt.LeftButton, Qt.NoModifier);
        mouseMove(widget, p2.x, p2.y, -1, Qt.LeftButton, Qt.NoModifier);
        compare(mini.dropTargetId, "col-2");
        verify(!mini.dropAsTab);
        // A drop target draws the target role, not the focus.
        verify(Qt.colorEqual(cell2.border.color, Spectrum.target));
        mouseRelease(widget, p2.x, p2.y, Qt.LeftButton, Qt.NoModifier);
        compare(map.movedCalls.length, 1);
        compare(map.movedCalls[0].from, "col-1");
        compare(map.movedCalls[0].to, "col-2");
        compare(map.tabbedCalls.length, 0);

        // Shift-drag shows tab-drop affordance and commits via tabCell.
        mousePress(widget, p1.x, p1.y, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(widget, p2.x, p2.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        compare(mini.dropTargetId, "col-2");
        verify(mini.dropAsTab);
        const tabIndicator = findChild(cell2, "tab-drop-indicator");
        verify(tabIndicator !== null && tabIndicator.visible);
        // A tab drop draws the accent edge and two tab segments in the
        // target and the accent, two roles that the theme keeps apart.
        verify(Qt.colorEqual(cell2.border.color, Appearance.accent));
        verify(Qt.colorEqual(tabIndicator.children[0].color, Spectrum.target));
        verify(Qt.colorEqual(tabIndicator.children[1].color, Appearance.accent));
        verify(!Qt.colorEqual(Spectrum.target, Appearance.accent));
        mouseRelease(widget, p2.x, p2.y, Qt.LeftButton, Qt.ShiftModifier);
        compare(map.tabbedCalls.length, 1);
        compare(map.tabbedCalls[0].from, "col-1");
        compare(map.tabbedCalls[0].to, "col-2");
        compare(map.movedCalls.length, 1);
        verify(!mini.dropAsTab);

        // Shift-drag in non-scrolling mode keeps normal moveCell behavior.
        map.mode = 0;
        map.changed();
        mousePress(widget, p1.x, p1.y, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(widget, p2.x, p2.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        verify(!mini.dropAsTab);
        mouseRelease(widget, p2.x, p2.y, Qt.LeftButton, Qt.ShiftModifier);
        compare(map.movedCalls.length, 2);
        compare(map.tabbedCalls.length, 1);

        // Mid-drag Shift press and release with stationary pointer update live state.
        map.mode = 2;
        map.changed();
        widget.forceActiveFocus();
        mousePress(widget, p1.x, p1.y, Qt.LeftButton, Qt.NoModifier);
        mouseMove(widget, p2.x, p2.y, -1, Qt.LeftButton, Qt.NoModifier);
        verify(!mini.dropAsTab);
        keyPress(Qt.Key_Shift);
        verify(mini.dropAsTab);
        mouseRelease(widget, p2.x, p2.y, Qt.LeftButton, Qt.ShiftModifier);
        keyRelease(Qt.Key_Shift);
        compare(map.tabbedCalls.length, 2);
        compare(map.tabbedCalls[1].from, "col-1");
        compare(map.tabbedCalls[1].to, "col-2");

        // Releasing Shift while stationary switches back to normal reorder.
        mousePress(widget, p1.x, p1.y, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(widget, p2.x, p2.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        verify(mini.dropAsTab);
        keyRelease(Qt.Key_Shift);
        verify(!mini.dropAsTab);
        mouseRelease(widget, p2.x, p2.y, Qt.LeftButton, Qt.NoModifier);
        compare(map.movedCalls.length, 3);
        compare(map.tabbedCalls.length, 2);

        // Mid-drag Shift toggle with pointer movement updates dropAsTab without focus.
        testCase.forceActiveFocus();
        mousePress(widget, p1.x, p1.y, Qt.LeftButton, Qt.NoModifier);
        mouseMove(widget, p2.x - 2, p2.y, -1, Qt.LeftButton, Qt.NoModifier);
        verify(!mini.dropAsTab);
        mouseMove(widget, p2.x, p2.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        verify(mini.dropAsTab);
        mouseMove(widget, p2.x + 2, p2.y, -1, Qt.LeftButton, Qt.NoModifier);
        verify(!mini.dropAsTab);
        mouseRelease(widget, p2.x + 2, p2.y, Qt.LeftButton, Qt.NoModifier);
        compare(map.movedCalls.length, 4);
        compare(map.tabbedCalls.length, 2);

        // Ineligible targets (same column or negative columnIndex) never activate dropAsTab.
        map.cells = [
            {
                "id": "col-1",
                "x": 0,
                "y": 0,
                "w": 0.5,
                "h": 1,
                "t": 0.2,
                "occupied": true,
                "focused": true,
                "urgent": false,
                "label": "1",
                "title": "Term",
                "windowId": "col-1",
                "columnIndex": 0
            },
            {
                "id": "col-1b",
                "x": 0.5,
                "y": 0,
                "w": 0.5,
                "h": 1,
                "t": 0.8,
                "occupied": true,
                "focused": false,
                "urgent": false,
                "label": "2",
                "title": "Docs",
                "windowId": "col-1b",
                "columnIndex": 0
            }
        ];
        map.changed();
        mousePress(widget, p1.x, p1.y, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(widget, p2.x, p2.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        verify(!mini.dropAsTab);
        mouseRelease(widget, p2.x, p2.y, Qt.LeftButton, Qt.ShiftModifier);
        compare(map.tabbedCalls.length, 2);
    }
}
