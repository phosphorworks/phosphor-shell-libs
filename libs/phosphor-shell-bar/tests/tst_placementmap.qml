// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Keyboard navigation tests for Phosphor.Bar.PlacementMap.
// Arrows, Home, End, and Enter match WorkspaceNavigator.
// Selection clamps at the ends and reconciles on model updates.
// Enter activates the selected cell without expanding the bar pane.

import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Widgets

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
            signal changed

            function activate(id) {
                activatedCells = activatedCells.concat([id]);
            }

            function moveCell(fromId, toId) {
            }

            function toggleFloat(id) {
            }

            function registerDropProxy(rect, cellRects) {
            }

            function unregisterDropProxy() {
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
}
