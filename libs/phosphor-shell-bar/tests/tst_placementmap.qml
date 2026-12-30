// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Keyboard navigation tests for Phosphor.Bar.PlacementMap.
// Arrows, Home, End, and Enter match WorkspaceNavigator.
// Selection clamps at the ends and reconciles on model updates.
// Enter activates the selected cell without expanding the bar pane.

import QtQuick
import QtQuick.Controls
import QtTest
import QtQml.Models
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
            property var windows: []
            property rect workArea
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
        const drawn = () => findChild(widget, "placement-picture").windows.length;
        compare(drawn(), 2);
        map.mode = 2;
        map.cells = [];
        map.changed();
        compare(drawn(), 0);
        map.cells = sampleCells().slice(0, 1);
        map.changed();
        compare(drawn(), 1);
        compare(widget.cells.length, 1);
    }

    function test_focusVisualsFollowActiveFocus() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "cells": sampleCells()
        });
        const widget = createTemporaryObject(widgetComponent, testCase, {
            "map": map
        });
        waitForRendering(widget);
        const picture = findChild(widget, "placement-picture");
        const selected = () => picture.windows.map(window => window.selected ? 1 : 0).join("");
        compare(selected(), "00", "no cell cursor when the widget is unfocused");
        widget.forceActiveFocus();
        compare(selected(), "010");
        keyClick(Qt.Key_Left);
        compare(selected(), "100");
        verify(widget.Accessible.name.includes("Editor"), widget.Accessible.name);
        keyClick(Qt.Key_End);
        compare(selected(), "001", "the cursor shows on an empty zone too");
        testCase.forceActiveFocus();
        compare(selected(), "00");
    }

    // A compositor can give no list of its workspaces. The map then has no current workspace.
    function test_theDescriptionHasNoNumberWithoutAWorkspace() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "mode": 2,
            "desktopCount": 0,
            "currentDesktop": -1
        });
        const widget = createTemporaryObject(widgetComponent, testCase, {
            "map": map
        });
        compare(widget.description, "Scrolling");
        map.desktopCount = 2;
        map.currentDesktop = 1;
        compare(widget.description, "Workspace 2, Scrolling");
        map.desktopCount = 0;
        map.currentDesktop = -1;
        compare(widget.description, "Scrolling");
    }

    // BAR-02 and BAR-03: the chip is a small picture with no text. The tooltip and
    // the accessible name have the workspace and the mode.
    function test_theChipIsAPictureWithADescription() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "mode": 2,
            "overflowRight": 2,
            "cells": sampleCells()
        });
        const widget = createTemporaryObject(widgetComponent, testCase, {
            "map": map
        });
        waitForRendering(widget);
        const picture = findChild(widget, "placement-picture");
        compare(picture.width, 28);
        compare(picture.height, 18);
        verify(widget.implicitWidth <= 48);
        compare(widget.implicitHeight, Appearance.barHeight - 12);
        verify(widget.description.includes("Workspace 1"), widget.description);
        verify(widget.description.includes("Scrolling"), widget.description);
        verify(widget.description.includes("2"), widget.description);
        verify(widget.Accessible.name.includes(widget.description));

        // An empty workspace is the outline of a screen, not its zones.
        const empty = findChild(widget, "placement-empty");
        verify(!empty.visible);
        const cells = sampleCells();
        cells[0].occupied = false;
        map.cells = cells;
        map.changed();
        compare(picture.windows.length, 1);
        map.cells = cells.map(cell => Object.assign({}, cell, {
                "occupied": false
            }));
        map.changed();
        compare(picture.windows.length, 0);
        verify(empty.visible);
    }

    // One small window that floats is a window on a screen, not a dot alone.
    function test_aFloatingWindowHasTheScreenAroundIt() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "mode": 0,
            "workArea": Qt.rect(0, 0, 800, 400),
            "cells": []
        });
        const live = createTemporaryObject(floatingLiveComponent, testCase);
        const facts = createTemporaryObject(floatingFactsComponent, testCase, {
            "live": live,
            "mapFor": () => map,
            "entries": [
                {
                    "id": "w0",
                    "name": "",
                    "active": true,
                    "urgent": false
                }
            ]
        });
        const widget = createTemporaryObject(widgetComponent, testCase, {
            "map": map,
            "facts": facts
        });
        const picture = findChild(widget, "placement-picture");
        const left = widget.Screen.virtualX, top = widget.Screen.virtualY;
        for (const frame of [[0, 0, 10, 10], [790, 390, 10, 10], [0, 0, 800, 400]]) {
            live.windows = [
                {
                    "stableId": "one",
                    "workspace": 1,
                    "frameX": frame[0] + left,
                    "frameY": frame[1] + top,
                    "frameWidth": frame[2],
                    "frameHeight": frame[3]
                }
            ];
            compare(picture.windows.length, 1);
            verify(findChild(widget, "placement-empty").visible);
            const shown = picture.windows[0];
            // The outline is 1 px from the edge of the picture and 1 px wide.
            verify(shown.x * 28 >= 2 && shown.y * 18 >= 2, JSON.stringify(shown));
            verify((shown.x + shown.w) * 28 <= 26.001 && (shown.y + shown.h) * 18 <= 16.001, JSON.stringify(shown));
            verify(shown.w * 28 >= 7.999 && shown.h * 18 >= 5.999, JSON.stringify(shown));
        }
        widget.destroy();
        wait(0);
    }

    Component {
        id: floatingLiveComponent

        QtObject {
            property bool connected: true
            property var workspaces: [
                {
                    "number": 1,
                    "layoutMode": "default"
                }
            ]
            property var windows: []
            property string focused: ""

            signal windowFramesSettled
            function focusWindow(id) {
                focused = id;
            }
        }
    }
    Component {
        id: floatingFactsComponent

        WorkspaceFacts {}
    }

    function test_thePictureHasTheWindowsThatFloat() {
        const window = (id, x, properties) => Object.assign({
                "stableId": id,
                "workspace": 1,
                "frameX": x,
                "frameY": 150,
                "frameWidth": 200,
                "frameHeight": 100
            }, properties ?? {});
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "mode": 0,
            "workArea": Qt.rect(0, 50, 800, 400),
            "windows": [
                {
                    "windowId": "app|below",
                    "w": 0.5
                },
                {
                    "windowId": "app|front",
                    "w": 0
                },
                {
                    "windowId": "app|back",
                    "w": 0
                }
            ],
            "cells": sampleCells().slice(0, 1)
        });
        const live = createTemporaryObject(floatingLiveComponent, testCase, {
            "windows": [window("front", 100, {
                    "focused": true
                }), window("back", 0), window("win-1", 0), window("below", 0), window("other", 0, {
                    "output": "OTHER-1"
                }), window("gone", 0, {
                    "minimized": true
                }), window("far", 0, {
                    "workspace": 2
                })]
        });
        const facts = createTemporaryObject(floatingFactsComponent, testCase, {
            "live": live,
            "screenName": "TEST-1",
            "mapFor": () => map,
            "entries": [
                {
                    "id": "w0",
                    "name": "",
                    "active": true,
                    "urgent": false
                }
            ]
        });
        const widget = createTemporaryObject(widgetComponent, testCase, {
            "map": map,
            "screenName": "TEST-1",
            "facts": facts
        });
        waitForRendering(widget);
        const picture = findChild(widget, "placement-picture");
        compare(picture.windows.length, 3, "the window in a cell counts once");
        compare(picture.windows.map(shown => shown.focused), [false, false, true]);
        compare(picture.windows.map(shown => shown.floating), [false, true, true]);
        const front = picture.windows[2];
        const origin = widget.Screen.virtualX;
        fuzzyCompare(front.x, (100 - origin) / 800, 0.001);
        fuzzyCompare(front.y, (150 - 50 - widget.Screen.virtualY) / 400, 0.001);
        fuzzyCompare(front.w, 200 / 800, 0.001);
        fuzzyCompare(front.h, 100 / 400, 0.001);
        // The controller changes the frame in place, and tells it at the end.
        live.windows[0].frameX = 200;
        live.windowFramesSettled();
        fuzzyCompare(findChild(widget, "placement-picture").windows[2].x, (200 - origin) / 800, 0.001);
        // After a change from tiling to snapping, no zone has a window and all windows show.
        const [zones, rows] = [map.cells, map.windows];
        map.cells = zones.map(cell => Object.assign({}, cell, {
                "occupied": false,
                "windowId": ""
            }));
        map.windows = rows.map(row => Object.assign({}, row, {
                "w": 0
            }));
        map.changed();
        compare(picture.windows.length, 4);
        verify(picture.windows.every(shown => shown.floating));
        map.cells = zones;
        map.windows = rows;
        map.changed();
        compare(picture.windows.length, 3);
        // A tiling layout can have windows off the screen.
        map.mode = 1;
        compare(picture.windows.length, 1);
        live.windows = live.windows.map(entry => Object.assign({}, entry, {
                "floating": entry.stableId === "back"
            }));
        compare(picture.windows.length, 2);
        // The cells of a new mode can come late. The windows show until then.
        const cells = map.cells;
        map.cells = [];
        map.changed();
        compare(picture.windows.length, 4);
        map.cells = cells;
        map.changed();
        compare(picture.windows.length, 2);
        // The dots and the picture tell the mode of the compositor.
        live.workspaces = [
            {
                "number": 1,
                "layoutMode": "luau"
            }
        ];
        compare(widget.mode, "custom");
        compare(facts.labels, ["Workspace 1, Custom layout"]);
        verify(widget.description.endsWith("Custom layout"), widget.description);
        // The end of the test destroys the facts first, and the widget still reads them.
        widget.destroy();
        wait(0);
    }

    function test_theChipTellsThatPlacementIsOff() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "mode": -1
        });
        const widget = createTemporaryObject(widgetComponent, testCase, {
            "map": map
        });
        compare(widget.mode, "off");
        verify(widget.description.endsWith("Placement off"), widget.description);
        verify(widget.facts.modeIcon(widget.mode) !== "tiling");
        map.mode = 1;
        compare(widget.mode, "autotile");
        verify(widget.description.endsWith("Tiling"), widget.description);
    }

    SignalSpy {
        id: expandSpy

        signalName: "expandRequested"
    }

    function test_aClickOpensTheMapAndTheRightButtonItsMenu() {
        const map = createTemporaryObject(fakeMapComponent, testCase, {
            "cells": sampleCells()
        });
        const widget = createTemporaryObject(widgetComponent, testCase, {
            "map": map,
            "width": 48,
            "height": 32
        });
        waitForRendering(widget);
        expandSpy.target = widget;
        expandSpy.clear();
        mouseClick(widget);
        compare(expandSpy.count, 1);
        compare(expandSpy.signalArguments[0][0], false);
        mouseClick(widget, 10, 10, Qt.RightButton);
        compare(expandSpy.count, 2);
        compare(expandSpy.signalArguments[1][0], true);
    }

    // The large map of the pane, with the gestures of its cells.
    Component {
        id: miniatureComponent

        FocusScope {
            id: miniatureHost

            property var map: null
            readonly property alias mini: miniature

            width: 90
            height: 40
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Shift)
                    miniature.setDragShift(true);
            }
            Keys.onReleased: event => {
                if (event.key === Qt.Key_Shift)
                    miniature.setDragShift(false);
            }

            PlacementMiniature {
                id: miniature

                anchors.fill: parent
                model: miniatureHost.map
                interactive: true
                ground: Appearance.recess
                onCellMoved: (fromId, toId) => miniatureHost.map.moveCell(fromId, toId)
                onCellTabbed: (fromId, toId) => miniatureHost.map.tabCell(fromId, toId)
            }
        }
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
        const widget = createTemporaryObject(miniatureComponent, testCase, {
            "map": map
        });
        const mini = widget.mini;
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
        const cursor = () => findChild(chip, "placement-picture").windows.some(window => window.selected);
        waitForRendering(chip);
        mouseClick(chip, chip.width - 2, chip.height / 2);
        verify(!chip.activeFocus, "a click gives the chip no focus");
        verify(!ring.visible);
        verify(!cursor());
        chip.forceActiveFocus(Qt.TabFocusReason);
        verify(ring.visible);
        verify(ring.x < 0, "the ring is outside the chip");
        verify(cursor());
    }

    Component {
        id: paneMapComponent
        QtObject {
            property int mode: 0
            property int currentDesktop: 0
            property var lens: null
            property real aspect: 16 / 9
            property var menuModel: []
            property var calls: []
            property rect workArea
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
            property string modeFault
            property int refusedMode: -1
            function setPlacementMode(mode) {
                calls = calls.concat([["mode", mode]]);
            }
            function clearModeFault() {
                modeFault = "";
                refusedMode = -1;
            }
            function applyMenuChoice(kind, id) {
                calls = calls.concat([[kind, id]]);
            }
            function activateNavigationWindow(id) {
                calls = calls.concat([["activate", id]]);
            }
            function moveNavigationWindowToDesktop(id, index) {
                calls = calls.concat([["desktop", id, index]]);
            }
        }
    }
    Component {
        id: mapPaneComponent
        MapPane {
            onWindowsRequested: menuFocused = false
        }
    }
    // The shell sets the token from the font of the user (ThemeSync), which this test does not have.
    function selectFont(family) {
        Design.Metrics.uiFont = family;
        Tokens.font_family_ui = Design.Metrics.fontUi;
    }

    property string familyBefore
    property size windowBefore

    function init() {
        familyBefore = Tokens.font_family_ui;
        windowBefore = Qt.size(testCase.Window.window.width, testCase.Window.window.height);
    }

    function cleanup() {
        Design.Metrics.textScale = 1;
        Design.Metrics.uiFont = "";
        Design.Metrics.density = "comfortable";
        Tokens.font_family_ui = familyBefore;
        testCase.Window.window.width = windowBefore.width;
        testCase.Window.window.height = windowBefore.height;
    }

    Component {
        id: paneWorkspacesComponent
        QtObject {
            property int count: 3
            property int active: 0
            property var names: ["Code", "", ""]
            property var urgent: []
            property var model: entries.map((entry, i) => ({
                        "name": entry.name || String(i + 1),
                        "workspaceId": entry.id,
                        "isActive": entry.active
                    }))
            property var entries: Array.from({
                "length": count
            }, (unused, i) => ({
                        "id": "desk-" + i,
                        "name": names[i] ?? "",
                        "active": i === active,
                        "urgent": urgent.includes(i)
                    }))
            property string switchedTo: ""
            function switchTo(id) {
                switchedTo = id;
            }
            property bool canRenameWorkspace: false
            property var renames: []
            signal renameFinished(string id, string error)
            // The answer to the next request, before the request returns.
            property string refusal: ""
            function renameWorkspace(id, name) {
                renames = renames.concat([[id, name]]);
                if (refusal !== "")
                    renameFinished(id, refusal);
                return true;
            }
        }
    }
    function paneOf(map, workspaces, properties) {
        const pane = createTemporaryObject(mapPaneComponent, testCase, Object.assign({
            "map": map,
            "workspaces": workspaces,
            "mapFor": () => map,
            "width": 640
        }, properties ?? {}));
        pane.height = Qt.binding(() => pane.implicitHeight);
        // A pointer handler takes no event outside of its window, but a button does.
        const window = testCase.Window.window;
        window.width = Math.max(window.width, 700);
        window.height = Math.max(window.height, 700);
        waitForRendering(pane);
        return pane;
    }
    function rightOf(item, pane) {
        return item.mapToItem(pane, item.width, 0).x;
    }

    // The name of the workspace gives way to the controls, also in a wide font and in compact density.
    function test_theHeaderOfTheMapPaneFits_data() {
        return [
            {
                "tag": "the design font",
                "family": "",
                "density": "comfortable",
                "width": 640
            },
            {
                "tag": "a wide font",
                "family": "JetBrains Mono",
                "density": "comfortable",
                "width": 640
            },
            {
                "tag": "compact",
                "family": "",
                "density": "compact",
                "width": 640
            },
            {
                "tag": "a narrow pane",
                "family": "JetBrains Mono",
                "density": "comfortable",
                "width": 360
            },
            {
                "tag": "a wide font, with the pen",
                "family": "JetBrains Mono",
                "density": "comfortable",
                "width": 640,
                "pen": true
            },
            {
                "tag": "a narrow pane, with the pen",
                "family": "JetBrains Mono",
                "density": "comfortable",
                "width": 360,
                "pen": true
            }
        ];
    }
    function test_theHeaderOfTheMapPaneFits(data) {
        selectFont(data.family);
        Design.Metrics.density = data.density;
        const map = createTemporaryObject(paneMapComponent, testCase);
        const workspaces = createTemporaryObject(paneWorkspacesComponent, testCase, {
            "names": ["A workspace with a name that is much too long for the header of a panel"],
            "canRenameWorkspace": data.pen === true
        });
        const pane = paneOf(map, workspaces, {
            "width": data.width
        });
        const header = findChild(pane, "map-pane-header");
        compare(header.text, workspaces.names[0]);
        const label = FocusChecks.itemsUnder(header, node => node.text === header.text && node.elide !== undefined)[0];
        const placement = findChild(pane, "map-pane-placement");
        const first = findChild(pane, data.pen ? "map-pane-rename" : "map-pane-overview");
        const close = findChild(pane, "map-pane-close");
        verify(first.visible);
        verify(label.width > 40, "the name has " + label.width + " px");
        verify(rightOf(label, pane) <= first.mapToItem(pane, 0, 0).x);
        verify(rightOf(close, pane) <= pane.width - Design.Metrics.pad + 0.5);
        verify(placement.mapToItem(pane, 0, 0).x >= Design.Metrics.pad - 0.5);
        verify(rightOf(placement, pane) <= pane.width - Design.Metrics.pad + 0.5);
        if (data.width === 640)
            verify(rightOf(placement, pane) <= first.mapToItem(pane, 0, 0).x);
        const navigator = findChild(pane, "map-pane-navigator");
        verify(rightOf(navigator, pane) <= pane.width - Design.Metrics.pad + 0.5);
        workspaces.names = [""];
        compare(header.text, "Windows");
    }

    function test_theMapPaneChoosesThePlacement() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase));
        const placement = findChild(pane, "map-pane-placement");
        compare(placement.value, "snapping");
        compare(placement.Accessible.name, "Placement");
        compare(placement.Accessible.description, "Snapping");
        placement.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        compare(map.calls, [["mode", 1]]);
        compare(placement.value, "snapping", "the service did not take the mode yet");
        map.mode = 1;
        compare(placement.value, "autotile");
        map.mode = -1;
        compare(placement.value, "");
        compare(placement.Accessible.description, "Placement off");
    }

    // The placement service refuses a mode that the user turned off for more than this desktop.
    function test_theMapPaneTellsWhyAModeIsRefused_data() {
        return [640, 360].map(width => ({
                    "tag": width + " px",
                    "width": width
                }));
    }
    function test_theMapPaneTellsWhyAModeIsRefused(data) {
        const map = createTemporaryObject(paneMapComponent, testCase, {
            "modeFault": "screen_off",
            "refusedMode": 1
        });
        const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase), {
            "width": data.width
        });
        const message = findChild(pane, "map-pane-refusal");
        verify(!message.visible, "a refusal from before the pane opened");
        const texts = [["mode_off", 2, "Scrolling is off in the settings"], ["screen_off", 1, "Tiling is off for this screen"], ["activity_off", 2, "Scrolling is off for this activity"], ["mode_rule", 1, "A rule sets the mode"], ["no_layout", 1, "No layout for this mode"], ["not_saved", 0, "Could not save the mode"]];
        for (const [fault, mode, text] of texts) {
            map.refusedMode = mode;
            map.modeFault = fault;
            compare(message.text, text);
            verify(message.visible);
            const label = FocusChecks.itemsUnder(message, node => node.text === text && node.lineCount !== undefined)[0];
            compare(label.lineCount, 1);
            verify(label.implicitWidth <= label.width);
        }
        const dismiss = FocusChecks.itemsUnder(message, node => node.text === "Dismiss" && node.clicked !== undefined)[0];
        const choice = findChild(pane, "map-pane-placement");
        dismiss.forceActiveFocus(Qt.TabFocusReason);
        message.dismissed();
        verify(!message.visible);
        verify(choice.activeFocus);
        verify(choice.visualFocus);
        // The message also goes when the desktop changes.
        map.modeFault = "not_saved";
        dismiss.forceActiveFocus(Qt.TabFocusReason);
        map.modeFault = "";
        verify(!message.visible);
        verify(choice.activeFocus);
    }

    // Text of another language can be longer. It wraps, and the panel grows.
    function test_aLongRefusalIsNotCut_data() {
        return [640, 360].map(width => ({
                    "tag": width + " px",
                    "width": width
                }));
    }
    function test_aLongRefusalIsNotCut(data) {
        Design.Metrics.textScale = 1.15;
        const map = createTemporaryObject(paneMapComponent, testCase);
        const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase), {
            "width": data.width
        });
        const before = pane.implicitHeight;
        const message = findChild(pane, "map-pane-refusal");
        const text = "Das Kacheln der Fenster ist für diese Aktivität ausgeschaltet";
        message.text = text;
        verify(message.visible);
        const label = FocusChecks.itemsUnder(message, node => node.text === text && node.lineCount !== undefined)[0];
        compare(label.font.pixelSize, Design.Metrics.textSize("textBody", 1.15));
        compare(label.lineCount, data.width === 360 ? 2 : 1);
        verify(!label.truncated);
        verify(label.contentWidth <= label.width);
        verify(label.height >= label.contentHeight);
        verify(message.height >= label.height + 2 * Design.Metrics.space12);
        tryVerify(() => pane.implicitHeight >= before + message.height);
    }

    // The bar shows the pane only when the drawer has started to open.
    Component {
        id: closedDrawerComponent
        FocusScope {
            width: 640
            height: 600
            visible: false
        }
    }
    function test_aMenuThatLoadsBeforeThePaneShowsTakesTheKeys() {
        const drawer = createTemporaryObject(closedDrawerComponent, testCase);
        const map = createTemporaryObject(paneMapComponent, testCase);
        const pane = mapPaneComponent.createObject(drawer, {
            "map": map,
            "workspaces": createTemporaryObject(paneWorkspacesComponent, testCase),
            "mapFor": () => map,
            "width": 640,
            "height": 600,
            "menuFocused": true
        });
        drawer.visible = true;
        pane.forceActiveFocus();
        waitForRendering(pane);
        compare(testCase.Window.activeFocusItem?.Accessible.name, "Back");
        findChild(pane, "map-pane-header").back();
        tryVerify(() => findChild(pane, "map-pane-navigator").activeFocus);
    }

    // The menu shows the layouts, a line and the actions of the mode.
    function test_theMenuOfTheMapPane() {
        const map = createTemporaryObject(paneMapComponent, testCase, {
            "menuModel": [
                {
                    "kind": "layout",
                    "id": "grid",
                    "name": "Grid",
                    "current": true
                },
                {
                    "kind": "layout",
                    "id": "columns",
                    "name": "Columns"
                },
                {
                    "kind": "verb",
                    "id": "snapAll"
                }
            ]
        });
        const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase), {
            "menuFocused": true
        });
        const menu = findChild(pane, "map-pane-menu");
        const navigator = findChild(pane, "map-pane-navigator");
        const rows = () => FocusChecks.itemsUnder(menu, node => node.objectName === "map-pane-menu-choice");
        verify(menu.visible && !navigator.visible);
        compare(findChild(pane, "map-pane-header").text, "Layout");
        compare(rows().map(row => row.text), ["Grid", "Columns", "Snap all windows"]);
        compare(rows().map(row => row.selected), [true, false, false]);
        const last = rows()[2];
        verify(last.mapToItem(menu, 0, 0).y > rows()[1].mapToItem(menu, 0, 0).y + rows()[1].height + Design.Metrics.space8, "a line before the actions");
        const view = findChild(pane, "map-pane-view");
        for (const row of rows()) {
            const button = row.children[0];
            button.forceActiveFocus(Qt.TabFocusReason);
            const ring = FocusChecks.itemsUnder(button, node => node.target === button && node.border !== undefined)[0];
            verify(ring.visible && FocusChecks.ringInside(ring, view), "the ring of " + row.text + " shows whole");
        }
        mouseClick(rows()[1]);
        compare(map.calls, [["layout", "columns"]]);
        verify(!menu.visible && navigator.visible);
        tryVerify(() => navigator.activeFocus);
        // The back button, and a mode with no layouts.
        pane.menuFocused = true;
        tryVerify(() => testCase.Window.activeFocusItem?.Accessible.name === "Back", 1000, "a screen reader has a name to say");
        findChild(pane, "map-pane-header").back();
        verify(navigator.visible);
        map.menuModel = [];
        pane.menuFocused = true;
        const empty = FocusChecks.itemsUnder(menu, node => node.text === "No layouts" && node.iconName !== undefined)[0];
        verify(empty.visible);
        // The actions stay when a mode has no layouts, and a strip has none.
        map.menuModel = [
            {
                "kind": "verb",
                "id": "snapAll"
            }
        ];
        verify(empty.visible);
        compare(rows().map(row => row.text), ["Snap all windows"]);
        map.mode = 2;
        verify(!empty.visible);
    }
    // A long list of layouts scrolls, and the actions stay in view.
    function test_aLongListOfLayoutsScrolls() {
        const layouts = Array.from({
            "length": 12
        }, (unused, i) => ({
                    "kind": "layout",
                    "id": "layout-" + i,
                    "name": "Layout " + i
                }));
        const map = createTemporaryObject(paneMapComponent, testCase, {
            "menuModel": layouts.concat([
                {
                    "kind": "verb",
                    "id": "snapAll"
                }
            ])
        });
        const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase), {
            "menuFocused": true
        });
        const list = findChild(pane, "map-pane-layouts");
        const rows = FocusChecks.itemsUnder(list, node => node.objectName === "map-pane-menu-choice");
        compare(rows.length, 12);
        verify(list.interactive);
        compare(list.height, 8 * Design.Metrics.listRowHeight + 2 * list.room);
        const shows = row => {
            const ring = FocusChecks.itemsUnder(row, node => node.target === row.children[0] && node.border !== undefined)[0];
            return ring.visible && FocusChecks.ringInside(ring, list) && FocusChecks.ringInside(ring, pane);
        };
        for (const height of [pane.height, 260]) {
            pane.height = height;
            waitForRendering(pane);
            for (const i of [11, 0]) {
                rows[i].children[0].forceActiveFocus(Qt.TabFocusReason);
                tryVerify(() => shows(rows[i]), 1000, "row " + i + " shows at the height " + height);
            }
        }
        map.menuModel = layouts.slice(0, 8);
        tryCompare(list, "interactive", false, 1000, "8 layouts fit");
    }

    // A compositor can give no list of its workspaces. The pane then ends with the map of the windows.
    function test_theMapPaneHasNoEmptyRowOfWorkspaces() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const workspaces = createTemporaryObject(paneWorkspacesComponent, testCase);
        const pane = paneOf(map, workspaces);
        const list = findChild(pane, "map-pane-desktops");
        const line = findChild(pane, "map-pane-desktops-line");
        tryCompare(list, "count", 3);
        verify(list.visible && line.visible);
        const tall = pane.implicitHeight;
        workspaces.count = 0;
        tryCompare(list, "count", 0);
        verify(!list.visible);
        verify(!line.visible);
        tryVerify(() => pane.implicitHeight < tall - list.parent.height, 1000, "the pane is " + pane.implicitHeight + " high, and was " + tall);
        workspaces.count = 3;
        tryVerify(() => list.visible && line.visible);
        tryCompare(pane, "implicitHeight", tall);
    }

    // Each workspace shows its windows and its name, or its number.
    function test_theWorkspacesOfTheMapPane() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const other = createTemporaryObject(paneMapComponent, testCase);
        other.windows = other.windows.slice(0, 1);
        const workspaces = createTemporaryObject(paneWorkspacesComponent, testCase);
        const pane = paneOf(map, workspaces, {
            "mapFor": index => index === 1 ? other : null
        });
        const list = findChild(pane, "map-pane-desktops");
        tryVerify(() => list.itemAtIndex(2) !== null);
        const choice = i => findChild(list.itemAtIndex(i), "desktop-choice");
        compare(choice(0).Accessible.name, "Code, 3 window(s)");
        compare(choice(1).Accessible.name, "Workspace 2, 1 window(s)");
        compare(choice(2).Accessible.name, "Workspace 3, 0 window(s)");
        verify(choice(0).Accessible.selected && !choice(1).Accessible.selected);
        // Another workspace tells that it needs the user. The current one shows its window.
        workspaces.urgent = [0, 1];
        tryVerify(() => choice(1)?.urgent === true);
        compare([0, 1, 2].map(i => choice(i).urgent), [false, true, false]);
        compare(choice(1).Accessible.description, "Needs attention, goes to this workspace");
        compare([0, 1, 2].map(i => findChild(choice(i), "desktop-urgent").visible), [false, true, false]);
        workspaces.urgent = [];
        tryVerify(() => choice(1)?.urgent === false);
        const picture = i => findChild(choice(i), "desktop-picture").windows;
        compare([0, 1, 2].map(i => picture(i).length), [3, 1, 0]);
        compare(picture(0).map(window => window.focused), [true, false, false]);
        verify(picture(1).every(window => !window.focused));
        const navigator = findChild(pane, "map-pane-navigator");
        navigator.select(2);
        compare(picture(0).map(window => window.focused), [false, false, true]);
        for (const i of [0, 2]) {
            choice(i).forceActiveFocus(Qt.TabFocusReason);
            const ring = findChild(choice(i), "desktop-choice-focus-ring");
            verify(ring.visible && FocusChecks.ringInside(ring, list), "the ring of workspace " + i + " shows whole");
        }
        fuzzyCompare(choice(0).mapToItem(pane, 0, 0).x, Design.Metrics.pad, 0.5);
        fuzzyCompare(rightOf(choice(2), pane), pane.width - Design.Metrics.pad, 0.5);
        mouseClick(choice(1));
        compare(workspaces.switchedTo, "desk-1");
    }
    // The press ends the rename, and the user still holds the key. Only a new press closes the pane.
    function test_aHeldEscapeEndsOnlyTheRename() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const workspaces = createTemporaryObject(paneWorkspacesComponent, testCase);
        workspaces.canRenameWorkspace = true;
        const pane = paneOf(map, workspaces);
        const list = findChild(pane, "map-pane-desktops");
        tryVerify(() => list.itemAtIndex(0) !== null);
        const choice = findChild(list.itemAtIndex(0), "desktop-choice");
        const field = () => findChild(list.itemAtIndex(0), "desktop-name-field");
        let closed = 0;
        pane.closeRequested.connect(() => closed += 1);
        choice.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_F2);
        tryVerify(() => field()?.activeFocus === true);
        heldKey.press(pane, Qt.Key_Escape);
        tryVerify(() => !field() && choice.activeFocus);
        for (let i = 0; i < 4; ++i)
            heldKey.repeat(pane, Qt.Key_Escape);
        heldKey.release(pane, Qt.Key_Escape);
        compare(closed, 0);
        keyClick(Qt.Key_Escape);
        compare(closed, 1);
    }
    // The field is there only when the compositor can give a new name.
    function test_theUserRenamesAWorkspaceInTheMapPane() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const workspaces = createTemporaryObject(paneWorkspacesComponent, testCase);
        const pane = paneOf(map, workspaces);
        const list = findChild(pane, "map-pane-desktops");
        tryVerify(() => list.itemAtIndex(2) !== null);
        const choice = i => findChild(list.itemAtIndex(i), "desktop-choice");
        const field = i => findChild(list.itemAtIndex(i), "desktop-name-field");
        const pen = findChild(pane, "map-pane-rename");
        const fault = findChild(pane, "map-pane-rename-fault");
        const type = text => Array.from(text).forEach(letter => keyClick(letter));
        verify(!pen.visible);
        choice(1).forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_F2);
        verify(!field(1));

        // The pen edits the current workspace. Escape keeps the old name, and the pane stays open.
        workspaces.canRenameWorkspace = true;
        tryVerify(() => pen.visible);
        waitForRendering(pane);
        let closed = 0;
        pane.closeRequested.connect(() => closed += 1);
        mouseClick(pen);
        tryVerify(() => field(0)?.activeFocus === true);
        compare(field(0).text, "Code");
        compare(field(0).selectedText, "Code");
        type("x");
        keyClick(Qt.Key_Escape);
        tryVerify(() => !field(0));
        compare(workspaces.renames.length, 0);
        compare(closed, 0);
        verify(choice(0).activeFocus && !choice(0).visualFocus);

        // F2 edits the workspace with the focus. A refusal keeps the field and its text.
        choice(1).forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_F2);
        tryVerify(() => field(1)?.activeFocus === true);
        compare(field(1).text, "");
        type(" mail ");
        keyClick(Qt.Key_Return);
        compare(workspaces.renames, [["desk-1", "mail"]]);
        keyClick(Qt.Key_Return);
        compare(workspaces.renames.length, 1, "one request at a time");
        workspaces.renameFinished("desk-1", "This name is too long.");
        compare(fault.text, "This name is too long.");
        verify(fault.visible && field(1).activeFocus);
        type("s");
        verify(!fault.visible);

        // A refusal can come at once. The user sees its reason too, and can try again.
        workspaces.refusal = "A name cannot be only a number.";
        keyClick(Qt.Key_Return);
        compare(workspaces.renames[1], ["desk-1", "mail s"]);
        compare(fault.text, "A name cannot be only a number.");
        verify(fault.visible && field(1).activeFocus && !field(1).readOnly);
        workspaces.refusal = "";

        // The items of the list are new when another workspace comes. The edit goes on.
        workspaces.count = 4;
        tryVerify(() => list.itemAtIndex(3) !== null && field(1)?.activeFocus === true);
        compare(field(1).text, " mail s");
        keyClick(Qt.Key_Return);
        compare(workspaces.renames[2], ["desk-1", "mail s"]);
        workspaces.renameFinished("desk-1", "");
        tryVerify(() => !field(1));
        workspaces.names = ["Code", "mail s"];
        tryVerify(() => choice(1)?.activeFocus === true, 1000, "the workspace with the new name has the focus");
        verify(choice(1).visualFocus, "a key started the edit, so the ring shows");
        verify(choice(1).Accessible.name.startsWith("mail s"));

        // The same name asks for nothing. The end of the connection closes the field.
        keyClick(Qt.Key_F2);
        tryVerify(() => field(1)?.activeFocus === true);
        keyClick(Qt.Key_Return);
        tryVerify(() => !field(1));
        compare(workspaces.renames.length, 3);
        keyClick(Qt.Key_F2);
        tryVerify(() => field(1) !== null);
        workspaces.canRenameWorkspace = false;
        tryVerify(() => !field(1));
        verify(!pen.visible);

        workspaces.canRenameWorkspace = true;
        tryVerify(() => pen.visible);
        pen.forceActiveFocus();
        workspaces.canRenameWorkspace = false;
        verify(!pen.visible);
        verify(findChild(pane, "map-pane-navigator").activeFocus, "a hidden button gets no keys");
    }
    function test_theRenameInTheMapPaneEndsWithoutItsFocusOrItsWorkspace() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const workspaces = createTemporaryObject(paneWorkspacesComponent, testCase, {
            "canRenameWorkspace": true
        });
        const pane = paneOf(map, workspaces);
        const list = findChild(pane, "map-pane-desktops");
        tryVerify(() => list.itemAtIndex(2) !== null);
        const choice = i => findChild(list.itemAtIndex(i), "desktop-choice");
        const field = i => findChild(list.itemAtIndex(i), "desktop-name-field");
        const fault = findChild(pane, "map-pane-rename-fault");
        const edit = i => {
            choice(i).forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_F2);
            tryVerify(() => field(i)?.activeFocus === true);
        };

        // The part that the user goes to keeps the focus.
        edit(1);
        choice(2).forceActiveFocus(Qt.TabFocusReason);
        tryVerify(() => !field(1));
        verify(choice(2).activeFocus);
        edit(1);
        mouseClick(choice(2));
        compare(workspaces.switchedTo, "desk-2");
        tryVerify(() => !field(1));
        verify(!choice(1).activeFocus);
        edit(1);
        findChild(pane, "map-pane-navigator").forceActiveFocus(Qt.TabFocusReason);
        tryVerify(() => !field(1));
        verify(findChild(pane, "map-pane-navigator").activeFocus);
        compare(workspaces.renames.length, 0);

        // The compositor takes the workspace away while its field shows a message.
        edit(2);
        keyClick("x");
        keyClick(Qt.Key_Return);
        workspaces.renameFinished("desk-2", "This name is too long.");
        verify(fault.visible);
        workspaces.count = 2;
        tryVerify(() => !fault.visible);
        tryVerify(() => choice(0)?.activeFocus === true, 1000, "the current workspace has the focus");
    }
    // The real list resets its model, and the test model above is a new one for each change.
    Component {
        id: resetRowsComponent
        ListModel {}
    }
    Component {
        id: resetWorkspacesComponent
        QtObject {
            id: resetWorkspaces

            property var entries: []
            property SortFilterProxyModel model: SortFilterProxyModel {}
            property bool canRenameWorkspace: true
            property var renames: []
            signal renameFinished(string id, string error)
            function switchTo(id) {
            }
            function renameWorkspace(id, name) {
                renames = renames.concat([[id, name]]);
                return true;
            }
            function publish(names) {
                const rows = resetRowsComponent.createObject(resetWorkspaces);
                names.forEach((name, i) => rows.append({
                        "workspaceId": "desk-" + i,
                        "name": name || String(i + 1),
                        "isActive": i === 0
                    }));
                model.model = rows;
                entries = names.map((name, i) => ({
                            "id": "desk-" + i,
                            "name": name,
                            "active": i === 0,
                            "urgent": false
                        }));
            }
        }
    }
    function resetPaneOf(names, properties) {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const workspaces = createTemporaryObject(resetWorkspacesComponent, testCase);
        workspaces.publish(names);
        const pane = paneOf(map, workspaces, properties);
        const list = findChild(pane, "map-pane-desktops");
        tryVerify(() => list.itemAtIndex(0) !== null);
        return {
            workspaces,
            pane,
            list,
            choice: i => findChild(list.itemAtIndex(i), "desktop-choice"),
            field: i => list.itemAtIndex(i) ? findChild(list.itemAtIndex(i), "desktop-name-field") : null,
            edit: function (i) {
                this.choice(i).forceActiveFocus(Qt.TabFocusReason);
                keyClick(Qt.Key_F2);
                tryVerify(() => this.field(i)?.activeFocus === true);
            }
        };
    }
    function typeText(text) {
        Array.from(text).forEach(letter => keyClick(letter));
    }
    function test_theRenameGoesOnWhenTheListResets_data() {
        return [
            {
                "tag": "the first edit",
                "again": false
            },
            {
                "tag": "the second edit of the same workspace",
                "again": true
            }
        ];
    }
    function test_theRenameGoesOnWhenTheListResets(data) {
        const test = resetPaneOf(["Code", "", ""], {});
        test.edit(1);
        if (data.again) {
            keyClick(Qt.Key_Escape);
            tryVerify(() => test.choice(1).activeFocus);
            test.edit(1);
        }
        typeText("mil");
        keyClick(Qt.Key_Left);
        keyClick(Qt.Key_Left);
        test.workspaces.publish(["Code", "", "", ""]);
        tryVerify(() => test.list.itemAtIndex(3) !== null);
        // A wrong focus ends the edit only after the events.
        wait(50);
        verify(test.field(1)?.activeFocus === true);
        typeText("a");
        compare(test.field(1).text, "mail");
        keyClick(Qt.Key_Return);
        compare(test.workspaces.renames, [["desk-1", "mail"]]);
        test.workspaces.renameFinished("desk-1", "");
        test.workspaces.publish(["Code", "mail", "", ""]);
        tryVerify(() => test.choice(1)?.activeFocus === true);
    }
    function test_theEditedWorkspaceStaysInView_data() {
        return [
            {
                "tag": "8 workspaces",
                "count": 8
            },
            {
                "tag": "14 workspaces",
                "count": 14
            }
        ];
    }
    function test_theEditedWorkspaceStaysInView(data) {
        const names = Array.from({
            "length": data.count
        }, () => "");
        const last = data.count - 1;
        const test = resetPaneOf(names, {
            "width": 640
        });
        test.list.positionViewAtIndex(last, ListView.Contain);
        tryVerify(() => test.list.itemAtIndex(last) !== null);
        test.edit(last);
        typeText("mail");
        test.workspaces.publish(names.concat([""]));
        tryVerify(() => {
            const field = test.field(last);
            const x = field?.mapToItem(test.list, 0, 0).x ?? -1;
            return field?.activeFocus === true && x >= 0 && x + field.width <= test.list.width;
        });
        compare(test.field(last).text, "mail");
    }
    // A name from another program can have spaces around it, or change during the edit.
    function test_anEditWithoutAChangeAsksForNothing() {
        const test = resetPaneOf(["Code", " Mail "], {});
        test.edit(1);
        keyClick(Qt.Key_Return);
        tryVerify(() => !test.field(1));
        test.edit(1);
        test.workspaces.publish(["Code", "Chat"]);
        tryVerify(() => test.field(1)?.activeFocus === true);
        keyClick(Qt.Key_Return);
        tryVerify(() => !test.field(1));
        compare(test.workspaces.renames, []);
    }
    function test_aRefusalShowsAfterTheUserLeftTheField() {
        const test = resetPaneOf(["Code", ""], {});
        const fault = findChild(test.pane, "map-pane-rename-fault");
        const view = findChild(test.pane, "map-pane-view");
        test.pane.height = 200;
        test.edit(1);
        typeText("mail");
        keyClick(Qt.Key_Return);
        findChild(test.pane, "map-pane-close").forceActiveFocus(Qt.TabFocusReason);
        wait(50);
        // The focused button is at the top, with the margin of the panel. The message comes below the view.
        verify(view.contentY < 8 && view.contentHeight - view.height > 40);
        test.workspaces.renameFinished("desk-1", "This name is too long.");
        verify(fault.visible);
        compare(test.field(1).text, "mail");
        verify(findChild(test.pane, "map-pane-close").activeFocus);
        // The message has its place only after the layout.
        wait(50);
        tryVerify(() => {
            const y = fault.mapToItem(view, 0, 0).y;
            return y >= 0 && y + fault.height <= view.height;
        }, 1000, "the message is in view");
    }
    // The user goes to another workspace while the answer is awaited. The list resets before the answer.
    function test_theUserWhoLeftTheFieldKeepsTheOtherFocus_data() {
        return [
            {
                "tag": "the name is accepted",
                "error": "",
                "byMouse": false
            },
            {
                "tag": "the name is refused",
                "error": "This name is too long.",
                "byMouse": false
            },
            {
                "tag": "the name is refused after a click",
                "error": "This name is too long.",
                "byMouse": true
            }
        ];
    }
    function test_theUserWhoLeftTheFieldKeepsTheOtherFocus(data) {
        const test = resetPaneOf(["Code", "", ""], {});
        const fault = findChild(test.pane, "map-pane-rename-fault");
        test.edit(0);
        typeText("mail");
        keyClick(Qt.Key_Return);
        if (data.byMouse)
            mouseClick(test.choice(2));
        test.choice(2).forceActiveFocus(data.byMouse ? Qt.MouseFocusReason : Qt.TabFocusReason);
        wait(50);
        verify(test.field(0) !== null, "the edit waits for its answer");
        test.workspaces.publish(["mail", "", ""]);
        tryVerify(() => test.choice(2)?.activeFocus === true, 1000, "the new list gives the focus back");
        compare(test.choice(2).visualFocus, !data.byMouse);
        test.workspaces.renameFinished("desk-0", data.error);
        wait(50);
        verify(test.choice(2).activeFocus);
        compare(fault.visible, data.error !== "");
        test.workspaces.publish(["mail", "", "", ""]);
        tryVerify(() => test.choice(2)?.activeFocus === true);
        wait(50);
        compare(fault.visible, data.error !== "", "a new list is no move of the user");
        testCase.forceActiveFocus();
        test.choice(2).forceActiveFocus(Qt.TabFocusReason);
        wait(50);
        compare(fault.visible, data.error !== "", "the user comes back to the same control");
        // The next control of the pane ends the edit.
        test.choice(1).forceActiveFocus(Qt.TabFocusReason);
        tryVerify(() => !test.field(0) && !fault.visible);
        verify(test.choice(1).activeFocus);
    }
    function test_theListScrollsOnlyWithoutTheField() {
        const names = Array.from({
            "length": 14
        }, () => "");
        const test = resetPaneOf(names, {
            "width": 640
        });
        verify(test.list.interactive);
        test.edit(0);
        verify(!test.list.interactive);
        typeText("mail");
        keyClick(Qt.Key_Return);
        verify(!test.list.interactive);
        const close = findChild(test.pane, "map-pane-close");
        close.forceActiveFocus(Qt.TabFocusReason);
        tryVerify(() => test.list.interactive);
        test.workspaces.renameFinished("desk-0", "This name is too long.");
        wait(50);
        verify(test.list.interactive);
        // The user can go back to the field.
        test.field(0).forceActiveFocus(Qt.TabFocusReason);
        wait(50);
        verify(test.field(0).activeFocus && !test.list.interactive);
        keyClick(Qt.Key_Escape);
        tryVerify(() => test.list.interactive && test.choice(0).activeFocus);
    }
    function test_theFieldKeepsItsSelectionWhenTheListResets_data() {
        return [
            {
                "tag": "nothing typed",
                "name": "Code",
                "keys": [],
                "text": "x"
            },
            {
                "tag": "at the end of the old name",
                "name": "Code",
                "keys": [[Qt.Key_End]],
                "text": "Codex"
            },
            {
                "tag": "a part of the old name",
                "name": "Code",
                "keys": [[Qt.Key_End], [Qt.Key_Left, Qt.ShiftModifier], [Qt.Key_Left, Qt.ShiftModifier]],
                "text": "Cox"
            },
            {
                "tag": "more of the old name",
                "name": "Code",
                "keys": [[Qt.Key_End], [Qt.Key_Left, Qt.ShiftModifier]],
                "after": [[Qt.Key_Left, Qt.ShiftModifier]],
                "text": "Cox"
            },
            {
                "tag": "another letter at the same position",
                "name": "A",
                "keys": [[Qt.Key_B]],
                "text": "bx"
            }
        ];
    }
    function test_theFieldKeepsItsSelectionWhenTheListResets(data) {
        const test = resetPaneOf(["", data.name], {});
        test.edit(1);
        data.keys.forEach(key => keyClick(key[0], key[1] ?? Qt.NoModifier));
        for (const names of [["", data.name, ""], ["", data.name, "", ""]]) {
            test.workspaces.publish(names);
            tryVerify(() => test.list.count === names.length && test.field(1)?.activeFocus === true);
        }
        (data.after ?? []).forEach(key => keyClick(key[0], key[1]));
        typeText("x");
        compare(test.field(1).text, data.text);
    }
    function test_aRefusalMovesNoRowDuringADrag() {
        const test = resetPaneOf(["Code", ""], {});
        const view = findChild(test.pane, "map-pane-view");
        const fault = findChild(test.pane, "map-pane-rename-fault");
        test.pane.height = 200;
        test.edit(1);
        typeText("mail");
        keyClick(Qt.Key_Return);
        view.contentY = 0;
        view.still = true;
        test.workspaces.renameFinished("desk-1", "This name is too long.");
        verify(fault.visible);
        wait(50);
        compare(view.contentY, 0);
        view.still = false;
        tryVerify(() => {
            const y = fault.mapToItem(view, 0, 0).y;
            return y >= 0 && y + fault.height <= view.height;
        }, 1000, "the message comes into view after the drag");
        view.contentY = 0;
        view.still = true;
        view.still = false;
        wait(50);
        compare(view.contentY, 0, "the next drag does not move the rows");
    }
    // The focus is out of the pane while the list resets or the answer comes.
    function test_theFocusComesBackToItsPlaceInTheList_data() {
        return [
            {
                "tag": "the edit",
                "edits": true
            },
            {
                "tag": "a workspace",
                "edits": false
            },
            {
                "tag": "the workspace with its new name",
                "edits": true,
                "accepts": true
            },
            {
                "tag": "the workspace before the list has its new name",
                "edits": true,
                "accepts": true,
                "keepsList": true
            }
        ];
    }
    function test_theFocusComesBackToItsPlaceInTheList(data) {
        const test = resetPaneOf(["Code", "", ""], {});
        test.choice(1).forceActiveFocus(Qt.TabFocusReason);
        if (data.edits) {
            test.edit(1);
            typeText("mail");
        }
        if (data.accepts)
            keyClick(Qt.Key_Return);
        testCase.forceActiveFocus();
        if (data.accepts)
            test.workspaces.renameFinished("desk-1", "");
        if (!data.keepsList) {
            test.workspaces.publish(["Code", "", "", ""]);
            tryVerify(() => test.list.count === 4);
        }
        wait(50);
        verify(testCase.activeFocus, "the pane takes the focus from no other control");
        test.list.forceActiveFocus(Qt.OtherFocusReason);
        const back = () => data.edits && !data.accepts ? test.field(1) : test.choice(1);
        tryVerify(() => back()?.activeFocus === true);
        if (data.edits && !data.accepts)
            compare(test.field(1).text, "mail");
    }
    function test_theAnswerTakesTheFocusFromNoOtherControl() {
        const test = resetPaneOf(["Code", ""], {});
        test.edit(1);
        typeText("mail");
        keyClick(Qt.Key_Return);
        test.choice(1).forceActiveFocus(Qt.TabFocusReason);
        testCase.forceActiveFocus();
        test.workspaces.renameFinished("desk-1", "");
        tryVerify(() => !test.field(1));
        wait(50);
        verify(testCase.activeFocus);
    }
    function test_theCurrentWorkspaceGetsTheFocusOfOneThatIsGone_data() {
        return [
            {
                "tag": "without an edit",
                "edits": false
            },
            {
                "tag": "its edit waits",
                "edits": true
            }
        ];
    }
    function test_theCurrentWorkspaceGetsTheFocusOfOneThatIsGone(data) {
        const test = resetPaneOf(["Code", "", ""], {});
        if (data.edits) {
            test.edit(2);
            typeText("mail");
            keyClick(Qt.Key_Return);
        }
        test.choice(2).forceActiveFocus(Qt.TabFocusReason);
        test.workspaces.publish(["Code", ""]);
        tryVerify(() => test.choice(0)?.activeFocus === true);
    }
    function test_theRefusalStaysWhenTheWorkspaceWithTheFocusGoes() {
        const test = resetPaneOf(["Code", "", ""], {});
        const fault = findChild(test.pane, "map-pane-rename-fault");
        test.edit(1);
        typeText("mail");
        keyClick(Qt.Key_Return);
        test.choice(2).forceActiveFocus(Qt.TabFocusReason);
        test.workspaces.renameFinished("desk-1", "This name is too long.");
        wait(50);
        test.workspaces.publish(["Code", ""]);
        tryVerify(() => test.choice(0)?.activeFocus === true);
        wait(50);
        verify(fault.visible);
        compare(test.field(1).text, "mail");
    }
    // The first request has no answer yet.
    function test_theUserSeesTheRefusalOfARequestThatWaits_data() {
        return [
            {
                "tag": "Escape"
            },
            {
                "tag": "another edit"
            }
        ];
    }
    function test_theUserSeesTheRefusalOfARequestThatWaits(data) {
        const test = resetPaneOf(["Code", ""], {});
        const fault = findChild(test.pane, "map-pane-rename-fault");
        test.edit(1);
        typeText("mail");
        keyClick(Qt.Key_Return);
        if (data.tag === "Escape") {
            keyClick(Qt.Key_Escape);
        } else {
            test.choice(0).forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_F2);
        }
        wait(50);
        test.workspaces.renameFinished("desk-1", "This name is too long.");
        verify(fault.visible);
        compare(fault.text, "This name is too long.");
        compare(test.field(1).text, "mail");
    }
    // The field tells that it waits, but not for an answer that comes at once.
    function test_theFieldShowsThatTheNameIsSaved() {
        const test = resetPaneOf(["Code", ""], {});
        const spinner = () => findChild(test.field(1), "desktop-name-wait");
        test.edit(1);
        typeText("mail");
        const padding = test.field(1).rightPadding;
        keyClick(Qt.Key_Return);
        verify(test.field(1).readOnly && !spinner().visible);
        test.workspaces.renameFinished("desk-1", "This name is too long.");
        wait(400);
        verify(!spinner().visible);
        compare(test.field(1).Accessible.description, "This name is too long.");

        keyClick(Qt.Key_Return);
        verify(!spinner().visible);
        tryVerify(() => spinner().visible, 1000);
        compare(test.field(1).text, "mail");
        compare(test.field(1).Accessible.description, "Saving the name");
        verify(test.field(1).rightPadding >= padding + spinner().width, "the text ends before the spinner");
        // The new field of a list that resets shows it too.
        test.workspaces.publish(["Code", "", ""]);
        tryVerify(() => test.list.count === 3 && test.field(1) !== null && spinner().visible);
        test.workspaces.renameFinished("desk-1", "This name is too long.");
        verify(!spinner().visible);
        compare(test.field(1).Accessible.description, "This name is too long.");
        compare(test.field(1).rightPadding, padding);
    }
    function test_theWindowsEndAboveTheField() {
        const test = resetPaneOf(["Code", ""], {});
        const picture = i => findChild(test.choice(i), "desktop-picture");
        const height = test.choice(1).height;
        compare(picture(1).height, 56);
        test.edit(1);
        const end = picture(1).mapToItem(test.list, 0, picture(1).height).y;
        fuzzyCompare(test.field(1).mapToItem(test.list, 0, 0).y - end, Design.Metrics.space4, 0.5);
        compare(picture(0).height, 56);
        compare(test.choice(1).height, height);
        keyClick(Qt.Key_Escape);
        tryVerify(() => picture(1).height === 56);
    }
    function longPane() {
        const test = resetPaneOf(Array.from({
            "length": 14
        }, () => ""), {
            "width": 640
        });
        test.isInside = i => {
            const cell = test.list.itemAtIndex(i);
            const x = cell ? cell.mapToItem(test.list, 0, 0).x : -1;
            return cell !== null && x >= -0.5 && x + cell.width <= test.list.width + 0.5;
        };
        return test;
    }
    function test_theWorkspaceWithTheFocusStaysInView() {
        const test = longPane();
        test.list.positionViewAtIndex(13, ListView.Contain);
        tryVerify(() => test.list.itemAtIndex(13) !== null);
        test.choice(13).forceActiveFocus(Qt.TabFocusReason);
        for (const count of [15, 15, 16]) {
            test.workspaces.publish(Array.from({
                "length": count
            }, () => ""));
            wait(50);
            tryVerify(() => test.isInside(13) && test.choice(13).activeFocus);
        }
    }
    function test_theUserScrollsPastTheWorkspaceWithTheFocus() {
        const test = longPane();
        test.choice(0).forceActiveFocus(Qt.TabFocusReason);
        const at = test.list.mapToItem(test.pane, 100, 40);
        for (let i = 0; i < 40; ++i)
            mouseWheel(test.pane, at.x, at.y, 0, -120);
        tryVerify(() => test.isInside(13) && test.list.itemAtIndex(0) === null);
        for (let i = 0; i < 40; ++i) {
            const before = test.list.contentX;
            mouseWheel(test.pane, at.x, at.y, 0, 120);
            wait(5);
            verify(before - test.list.contentX <= 60.5, "one step of the wheel at " + before);
        }
        tryVerify(() => test.isInside(0) && test.choice(0).activeFocus);
    }
    function test_theFieldComesIntoViewWithTheFocus() {
        const test = longPane();
        test.edit(4);
        typeText("mail");
        keyClick(Qt.Key_Return);
        test.choice(5).forceActiveFocus(Qt.TabFocusReason);
        tryVerify(() => test.list.interactive);
        test.list.contentX = test.list.itemAtIndex(4).x + 40;
        verify(!test.isInside(4));
        test.field(4).forceActiveFocus(Qt.BacktabFocusReason);
        tryVerify(() => test.isInside(4) && test.field(4).activeFocus);
    }
    function test_manyWorkspacesOfTheMapPaneScroll() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const workspaces = createTemporaryObject(paneWorkspacesComponent, testCase, {
            "count": 14,
            "active": 9
        });
        const pane = paneOf(map, workspaces);
        const list = findChild(pane, "map-pane-desktops");
        const inside = i => {
            const cell = list.itemAtIndex(i);
            if (!cell)
                return false;
            const x = cell.mapToItem(list, 0, 0).x;
            return x >= -0.5 && x + cell.width <= list.width + 0.5;
        };
        tryVerify(() => inside(9), 1000, "the current workspace shows");
        verify(list.itemAtIndex(9).width >= 96);
        const before = list.contentX;
        const at = list.mapToItem(pane, 100, 40);
        mouseWheel(pane, at.x, at.y, 0, 120);
        tryVerify(() => list.contentX < before);
        for (let i = 0; i < 40; ++i)
            mouseWheel(pane, at.x, at.y, 0, 120);
        tryVerify(() => inside(0));
        const first = findChild(list.itemAtIndex(0), "desktop-choice");
        fuzzyCompare(first.mapToItem(pane, 0, 0).x, Design.Metrics.pad, 0.5);
    }
    // The list keeps its items when another workspace becomes the current one.
    function test_theCurrentWorkspaceComesIntoView() {
        const rows = createTemporaryQmlObject("import QtQml.Models; ListModel {}", testCase);
        const workspaces = createTemporaryObject(paneWorkspacesComponent, testCase, {
            "count": 14
        });
        workspaces.entries.forEach((entry, i) => rows.append({
                "name": entry.name || String(i + 1),
                "workspaceId": entry.id,
                "isActive": entry.active
            }));
        workspaces.model = rows;
        const pane = paneOf(createTemporaryObject(paneMapComponent, testCase), workspaces);
        const list = findChild(pane, "map-pane-desktops");
        const inside = i => {
            const cell = list.itemAtIndex(i);
            const x = cell ? cell.mapToItem(list, 0, 0).x : -1;
            return cell !== null && x >= -0.5 && x + cell.width <= list.width + 0.5;
        };
        tryVerify(() => inside(0));
        findChild(list.itemAtIndex(0), "desktop-choice").forceActiveFocus(Qt.MouseFocusReason);
        workspaces.active = 12;
        rows.setProperty(0, "isActive", false);
        rows.setProperty(12, "isActive", true);
        tryVerify(() => inside(12), 1000, "the current workspace shows");
        // A drop on a list that is not at its start goes to the workspace below the pointer.
        const map = pane.map;
        const tile = FocusChecks.itemsUnder(pane, node => node.objectName === "window-map-tile")[1];
        const from = tile.mapToItem(pane, 30, 30);
        const target = findChild(list.itemAtIndex(11), "desktop-choice");
        const to = target.mapToItem(pane, target.width / 2, target.height / 2);
        mousePress(pane, from.x, from.y);
        mouseMove(pane, from.x, from.y + 30, -1, Qt.LeftButton);
        mouseMove(pane, to.x, to.y, -1, Qt.LeftButton);
        mouseRelease(pane, to.x, to.y);
        compare(map.calls, [["desktop", "win-1", 11]]);
        // The keyboard brings a workspace into view.
        findChild(list.itemAtIndex(8), "desktop-choice")?.forceActiveFocus(Qt.TabFocusReason);
        tryVerify(() => inside(8));
        // At each end of the view, the focus ring shows whole.
        for (const i of [7, 6, 5, 6, 7, 8, 9, 10, 11, 12, 13]) {
            tryVerify(() => list.itemAtIndex(i) !== null);
            const choice = findChild(list.itemAtIndex(i), "desktop-choice");
            choice.forceActiveFocus(Qt.TabFocusReason);
            const ring = findChild(choice, "desktop-choice-focus-ring");
            tryVerify(() => ring.visible && FocusChecks.ringInside(ring, list), 1000, "the ring of workspace " + i + " shows whole");
        }
    }

    // A drag from the picture to a workspace moves the window there.
    function test_aDragMovesAWindowToAWorkspaceOfTheMapPane() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase));
        const tile = FocusChecks.itemsUnder(pane, node => node.objectName === "window-map-tile")[1];
        const list = findChild(pane, "map-pane-desktops");
        const choice = i => findChild(list.itemAtIndex(i), "desktop-choice");
        const mark = i => findChild(choice(i), "desktop-drop").visible;
        const from = tile.mapToItem(pane, 30, 30);
        const at = i => choice(i).mapToItem(pane, choice(i).width / 2, choice(i).height / 2);
        mousePress(pane, from.x, from.y);
        mouseMove(pane, from.x, from.y + 30, -1, Qt.LeftButton);
        verify(![0, 1, 2].some(mark));
        mouseMove(pane, at(0).x, at(0).y, -1, Qt.LeftButton);
        verify(![0, 1, 2].some(mark), "the window is on this workspace now");
        mouseMove(pane, at(2).x, at(2).y, -1, Qt.LeftButton);
        compare([0, 1, 2].map(mark), [false, false, true]);
        // The pointer is on the target, and its color is only the one of a target.
        tryVerify(() => choice(2).hovered);
        wait(300);
        verify(Qt.colorEqual(choice(2).background.color, Design.Theme.card), choice(2).background.color);
        const card = findChild(choice(2), "desktop-drag-card");
        verify(card.visible && !findChild(pane, "window-map-drag-card").visible);
        compare(card.text, "Document 1");
        verify(card.width <= card.parent.width);
        mouseRelease(pane, at(2).x, at(2).y);
        compare(map.calls, [["desktop", "win-1", 2]]);
        verify(![0, 1, 2].some(mark));
        compare(pane.workspaces.switchedTo, "");
    }

    // The icon of an app can have a different name than the app. The list of the apps tells it.
    Component {
        id: appsComponent
        QtObject {
            property var items: []
            // A change in this object tells nobody, as in the real list.
            readonly property var icons: ({
                    "org.example.console": "utilities-terminal"
                })
            function appById(id) {
                return icons[id] ? {
                    "desktopIcon": icons[id]
                } : {};
            }
        }
    }
    function test_theMapPaneTakesTheIconsOfTheApps() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        map.windows = map.windows.map((window, i) => Object.assign({}, window, {
                "appId": ["org.example.console", "other", "org.example.console"][i],
                // The service gives the name of the desktop file as the name of the icon.
                "iconName": ["", "", "org.example.console"][i]
            }));
        map.cells = map.windows;
        const apps = createTemporaryObject(appsComponent, testCase);
        const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase), {
            "appsModel": apps
        });
        const tiles = FocusChecks.itemsUnder(pane, node => node.objectName === "window-map-tile");
        compare(tiles[0].iconSource, "utilities-terminal");
        compare(tiles[1].iconSource, "other");
        compare(tiles[2].iconSource, "utilities-terminal");
        // The list of the apps can come later than the window.
        apps.icons["org.example.console"] = "system-file-manager";
        compare(tiles[0].iconSource, "utilities-terminal");
        apps.items = [1];
        compare(tiles[0].iconSource, "system-file-manager");
        // The name of the desktop file has its own capital letters, and the id of the app does not.
        const iconOf = (appId, iconName) => findChild(pane, "map-pane-navigator").iconOf({
                "appId": appId,
                "iconName": iconName
            });
        compare(iconOf("org.example.console", "org.example.Console"), "system-file-manager");
        compare(iconOf("org.example.console", "org.example.Console.desktop"), "system-file-manager");
        // An app that is not in the list, and a real name of an icon.
        compare(iconOf("org.example.other", "org.example.Other"), "org.example.Other");
        compare(iconOf("org.example.console", "console-with-tabs"), "console-with-tabs");
    }

    // In a panel that scrolls, a drag from the list moves the window and not the panel.
    function test_aDragFromTheListInALowMapPane() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase));
        pane.height = 240;
        waitForRendering(pane);
        const view = findChild(pane, "map-pane-view");
        verify(view.interactive);
        const navigator = findChild(pane, "map-pane-navigator");
        const row = findChild(pane, "windowTitles").itemAtIndex(2);
        const from = row.mapToItem(pane, 40, 10);
        mousePress(pane, from.x, from.y);
        for (let i = 1; i < 8; ++i)
            mouseMove(pane, from.x, from.y - 10 * i, -1, Qt.LeftButton);
        compare(navigator.draggedId, "win-2");
        compare(view.contentY, 0);
        mouseRelease(pane, from.x, from.y - 70);
        compare(navigator.draggedId, "");
    }

    // A workspace that the panel cuts away takes no window.
    function test_aDropBelowALowMapPane() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase));
        const desktops = findChild(pane, "map-pane-desktops");
        const tile = FocusChecks.itemsUnder(pane, node => node.objectName === "window-map-tile")[1];
        pane.height = 240;
        waitForRendering(pane);
        const from = tile.mapToItem(pane, 30, 30);
        const choice = findChild(desktops.itemAtIndex(2), "desktop-choice");
        const to = choice.mapToItem(pane, choice.width / 2, choice.height / 2);
        verify(to.y > pane.height);
        mousePress(pane, from.x, from.y);
        mouseMove(pane, from.x, from.y + 30, -1, Qt.LeftButton);
        mouseMove(pane, to.x, to.y, -1, Qt.LeftButton);
        compare(findChild(pane, "map-pane-navigator").draggedId, "win-1");
        mouseRelease(pane, to.x, to.y);
        compare(map.calls, []);
    }

    // A zone that the panel cuts away takes no window. The panel stays where it is when a drag takes the
    // focus, and the target follows when the user scrolls the panel below the pointer.
    function test_aDragInALowMapPaneFollowsThePicture() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase));
        const navigator = findChild(pane, "map-pane-navigator");
        const view = findChild(pane, "map-pane-view");
        const tiles = FocusChecks.itemsUnder(pane, node => node.objectName === "window-map-tile");
        pane.height = 200;
        waitForRendering(pane);
        findChild(findChild(pane, "map-pane-desktops").itemAtIndex(0), "desktop-choice").forceActiveFocus(Qt.TabFocusReason);
        const most = view.contentHeight - view.height;
        view.contentY = Math.min(most, 80);
        const at = view.contentY;
        verify(at > 40);
        const from = tiles[1].mapToItem(pane, 30, tiles[1].height - 20);
        const to = tiles[0].mapToItem(pane, 30, tiles[0].height - 20);
        verify(to.y > 0 && to.y < pane.height);
        mousePress(pane, from.x, from.y);
        mouseMove(pane, from.x, from.y - 20, -1, Qt.LeftButton);
        mouseMove(pane, to.x, to.y, -1, Qt.LeftButton);
        verify(navigator.activeFocus);
        compare(view.contentY, at, "the panel stays");
        verify(tiles[0].dropTarget);
        // The tile goes up, out of the pointer.
        view.contentY = most;
        const now = tiles[0].mapToItem(pane, 0, 0);
        compare(tiles[0].dropTarget, to.y >= now.y && to.y < now.y + tiles[0].height);
        const point = navigator.mapFromItem(pane, to.x, to.y);
        fuzzyCompare(navigator.dragPoint.y, point.y, 1);
        view.contentY = 0;
        // Below the panel, where the picture still is.
        const cut = tiles[0].mapToItem(pane, 30, tiles[0].height - 4);
        verify(cut.y > pane.height);
        mouseMove(pane, cut.x, cut.y, -1, Qt.LeftButton);
        verify(!tiles[0].dropTarget);
        mouseRelease(pane, cut.x, cut.y);
        compare(map.calls, []);
    }

    // Tab leaves the navigator and comes back to it, and then its cursor shows: the windows are one
    // Tab stop. Each control has a name.
    function test_tabComesBackToTheNavigatorWithItsRing() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase));
        const navigator = findChild(pane, "map-pane-navigator");
        tryVerify(() => navigator.activeFocus);
        const cursors = () => FocusChecks.itemsUnder(navigator, node => node.objectName === "window-map-tile-cursor" && node.visible).length;
        compare(cursors(), 0, "no ring when the pane opens");
        const names = [];
        for (let i = 0; i < 30; ++i) {
            keyClick(Qt.Key_Tab);
            if (navigator.activeFocus)
                break;
            const item = testCase.Window.activeFocusItem;
            names.push(item.Accessible.name);
        }
        verify(navigator.activeFocus, "Tab comes back to the navigator");
        compare(names, ["Code, 3 window(s)", "Workspace 2, 3 window(s)", "Workspace 3, 3 window(s)", "Placement", "Open the overview", "Close"]);
        compare(cursors(), 1, "the cursor shows its ring after Tab");
    }
    function test_theMapPaneClosesAndOpensTheOverview() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase));
        const closed = [];
        let overview = 0;
        pane.closeRequested.connect(restoreFocus => closed.push(restoreFocus));
        pane.overviewRequested.connect(() => ++overview);
        keyClick(Qt.Key_Escape);
        compare(closed, [true]);
        mouseClick(findChild(pane, "map-pane-close"));
        compare(closed, [true, true]);
        // The click gave the button the focus.
        findChild(pane, "map-pane-navigator").forceActiveFocus();
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Return);
        compare(map.calls, [["activate", "win-1"]]);
        compare(closed, [true, true, false], "the window gets the focus");
        const button = findChild(pane, "map-pane-overview");
        mouseClick(button);
        compare(overview, 1);
        verify(button.activeFocus);
        pane.overviewAvailable = false;
        verify(!button.visible);
        verify(findChild(pane, "map-pane-navigator").activeFocus, "a hidden button gets no keys");
        keyClick(Qt.Key_Space);
        compare(overview, 1);
    }
    // A low screen makes the pane shorter than its content, which then scrolls.
    function test_aLowMapPaneScrolls() {
        const map = createTemporaryObject(paneMapComponent, testCase);
        const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase));
        const view = findChild(pane, "map-pane-view");
        verify(!view.interactive, "the pane has the height of its content");
        pane.height = 240;
        waitForRendering(pane);
        verify(view.interactive);
        const last = findChild(findChild(pane, "map-pane-desktops").itemAtIndex(2), "desktop-choice");
        last.forceActiveFocus(Qt.TabFocusReason);
        tryVerify(() => FocusChecks.ringInside(findChild(last, "desktop-choice-focus-ring"), pane), 1000, "the focus comes into view");
    }
    // With no placement, the windows come from the compositor, and it gives the focus.
    function test_theMapPaneShowsTheWindowsWithNoPlacement() {
        const map = createTemporaryObject(paneMapComponent, testCase, {
            "mode": -1,
            "windows": [],
            "cells": [],
            "workArea": Qt.rect(0, 0, 800, 400)
        });
        const window = (id, workspace, x) => ({
                    "stableId": id,
                    "title": "Window " + id,
                    "appId": "org.example.app",
                    "workspace": workspace,
                    "frameX": testCase.Screen.virtualX + x,
                    "frameY": testCase.Screen.virtualY + 100,
                    "frameWidth": 400,
                    "frameHeight": 200
                });
        const live = createTemporaryObject(floatingLiveComponent, testCase, {
            "windows": [window("one", 1, 0), window("two", 1, 200), window("three", 2, 0), Object.assign(window("four", 2, 0), {
                    "minimized": true
                })]
        });
        const workspaces = createTemporaryObject(paneWorkspacesComponent, testCase);
        const pane = paneOf(map, workspaces);
        pane.facts.live = live;
        const navigator = findChild(pane, "map-pane-navigator");
        tryCompare(navigator.windows, "length", 2);
        const tiles = FocusChecks.itemsUnder(navigator, node => node.objectName === "window-map-tile");
        compare(tiles.map(tile => tile.label), ["Window one", "Window two"]);
        // The focus moves no row, and the picture of the workspace has the focused window on top.
        const names = () => navigator.windows.map(window => window.title);
        live.windows = live.windows.map(window => Object.assign({}, window, {
                "focused": window.stableId === "one"
            }));
        compare(names(), ["Window one", "Window two"]);
        const desktop = findChild(findChild(pane, "map-pane-desktops").itemAtIndex(0), "desktop-picture");
        compare(desktop.windows.map(window => window.x), [0.25, 0]);
        verify(tiles[0].z > tiles[1].z);
        compare(findChild(pane, "map-pane-placement").Accessible.description, "Placement off");
        const list = findChild(pane, "map-pane-desktops");
        compare([0, 1, 2].map(i => findChild(list.itemAtIndex(i), "desktop-picture").windows.length), [2, 1, 0]);
        compare(pane.facts.minimizedWindows(1).map(window => window.windowId), ["four"]);
        compare(pane.facts.screenName, pane.screenName);
        // A minimized window of this workspace is in the list and not on the picture.
        live.windows = live.windows.concat([Object.assign(window("five", 1, 0), {
                "minimized": true
            })]);
        tryCompare(navigator.windows, "length", 3);
        tryVerify(() => findChild(navigator, "windowTitles").itemAtIndex(2)?.place === "minimized");
        compare(FocusChecks.itemsUnder(navigator, node => node.objectName === "window-map-tile").length, 2);
        verify(findChild(list.itemAtIndex(1), "desktop-choice").Accessible.name.endsWith("2 window(s)"));
        mouseClick(tiles[1], tiles[1].width - 5, 5);
        compare(live.focused, "two");
        compare(map.calls, []);
        pane.destroy();
        wait(0);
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
        const widget = createTemporaryObject(miniatureComponent, testCase, {
            "map": map
        });
        waitForRendering(widget);

        const mini = widget.mini;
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

    Component {
        id: dynamicPaneMapComponent
        QtObject {
            property int mode: -1
            property string modeId: "monocle"
            property bool modesKnown: true
            property var availableModes: [
                {
                    "id": "snapping",
                    "name": "Snapping",
                    "icon": "view-grid-symbolic",
                    "layoutSupport": "placement"
                },
                {
                    "id": "monocle",
                    "name": "Monocle",
                    "icon": "view-fullscreen",
                    "layoutSupport": "none"
                }
            ]
            property var modeDescriptor: modeDescriptorFor(modeId)
            property int currentDesktop: 0
            property var lens: null
            property real aspect: 16 / 9
            property var menuModel: []
            property var calls: []
            property rect workArea
            property var windows: []
            property var cells: []
            property string modeFault: ""
            property int refusedMode: -1
            property string refusedModeId: ""
            signal changed
            function modeDescriptorFor(id) {
                return availableModes.find(entry => entry.id === id) ?? ({});
            }
            function refreshMenu() {
            }
            function setPlacementModeId(id) {
                calls = calls.concat([["modeId", id]]);
            }
            function clearModeFault() {
                modeFault = "";
                refusedMode = -1;
                refusedModeId = "";
            }
            function applyMenuChoice(kind, id) {
                calls = calls.concat([[kind, id]]);
            }
        }
    }

    function test_dynamicModesChoiceMenuAndModelessHiding() {
        const map = createTemporaryObject(dynamicPaneMapComponent, testCase, {
            "menuModel": [
                {
                    "kind": "preset",
                    "id": "monocle:focus",
                    "name": "Focus",
                    "current": true
                },
                {
                    "kind": "modeAction",
                    "id": "cycleTop",
                    "name": "Cycle Top"
                }
            ]
        });
        const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase), {
            "menuFocused": true
        });
        const placement = findChild(pane, "map-pane-placement");
        verify(placement !== null && placement.visible);
        compare(placement.options.length, 2);
        compare(placement.value, "monocle");
        compare(placement.Accessible.description, "Monocle");

        // Picking a mode calls setPlacementModeId with the canonical string ID.
        placement.picked("snapping");
        compare(map.calls, [["modeId", "snapping"]]);

        // mode_unavailable formats with the dynamic mode's name.
        map.refusedModeId = "monocle";
        map.modeFault = "mode_unavailable";
        const message = findChild(pane, "map-pane-refusal");
        compare(message.text, "Monocle is not available");
        map.clearModeFault();

        // Preset and modeAction rows render and dispatch through applyMenuChoice.
        const menu = findChild(pane, "map-pane-menu");
        const rows = () => FocusChecks.itemsUnder(menu, node => node.objectName === "map-pane-menu-choice");
        compare(rows().map(r => r.text), ["Focus", "Cycle Top"]);
        compare(rows().map(r => r.selected), [true, false]);
        mouseClick(rows()[1]);
        compare(map.calls[map.calls.length - 1], ["modeAction", "cycleTop"]);

        // With layoutSupport == "none" and actions present, empty "No layouts" state stays hidden.
        pane.menuFocused = true;
        map.menuModel = [
            {
                "kind": "modeAction",
                "id": "cycleTop",
                "name": "Cycle Top"
            }
        ];
        const empty = FocusChecks.itemsUnder(menu, node => node.text === "No layouts" && node.iconName !== undefined)[0];
        verify(!empty.visible);

        // 0 available modes (modeless) hides PlacementChoice cleanly.
        map.availableModes = [];
        map.modeId = "";
        verify(!placement.visible);
        tryVerify(() => findChild(pane, "map-pane-placement") === null);
    }

    function test_modelessUnloadRecoversFocusFromPlacementAndRefusal() {
        // Case 1: focus on PlacementChoice when all modes unload (both windows and menu views).
        for (const menuFocused of [false, true]) {
            const map = createTemporaryObject(dynamicPaneMapComponent, testCase);
            const pane = paneOf(map, createTemporaryObject(paneWorkspacesComponent, testCase), {
                "menuFocused": menuFocused
            });
            const placement = findChild(pane, "map-pane-placement");
            verify(placement !== null && placement.visible);
            placement.forceActiveFocus(Qt.TabFocusReason);
            tryVerify(() => placement.activeFocus);

            map.availableModes = [];
            map.modeId = "";
            tryVerify(() => findChild(pane, "map-pane-placement") === null);
            tryVerify(() => {
                const focused = testCase.Window.activeFocusItem;
                return focused !== null && focused !== pane && focused.visible && focused.enabled;
            });
            const expectedTarget = menuFocused ? FocusChecks.itemsUnder(findChild(pane, "map-pane-header"), node => node.iconName === "back")[0] : findChild(pane, "map-pane-navigator");
            tryVerify(() => expectedTarget.activeFocus);
        }

        // Case 2: focus on refusalMessage dismiss button when all modes unload.
        const mapWithFault = createTemporaryObject(dynamicPaneMapComponent, testCase);
        const paneWithFault = paneOf(mapWithFault, createTemporaryObject(paneWorkspacesComponent, testCase));
        mapWithFault.refusedModeId = "monocle";
        mapWithFault.modeFault = "mode_unavailable";
        const message = findChild(paneWithFault, "map-pane-refusal");
        tryVerify(() => message.visible);
        const dismiss = FocusChecks.itemsUnder(message, node => node.text === "Dismiss" && node.clicked !== undefined)[0];
        verify(!!dismiss);
        dismiss.forceActiveFocus(Qt.TabFocusReason);
        tryVerify(() => dismiss.activeFocus);

        mapWithFault.availableModes = [];
        mapWithFault.modeId = "";
        tryVerify(() => !message.visible);
        tryVerify(() => findChild(paneWithFault, "map-pane-placement") === null);
        tryVerify(() => {
            const focused = testCase.Window.activeFocusItem;
            return focused !== null && focused !== paneWithFault && focused.visible && focused.enabled;
        });
        tryVerify(() => findChild(paneWithFault, "map-pane-navigator").activeFocus);
    }
}
