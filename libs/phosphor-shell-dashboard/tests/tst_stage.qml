// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Dashboard

TestCase {
    id: testCase
    name: "StageOverview"
    when: windowShown
    visible: true
    width: 1440
    height: 900
    Component {
        id: mapComponent
        QtObject {
            property var windows: [
                {
                    id: "a",
                    windowId: "a",
                    title: "Editor",
                    focused: true
                },
                {
                    id: "b",
                    windowId: "b",
                    title: "Browser"
                }
            ]
            property var cells: []
            property rect workArea: Qt.rect(0, 76, 1440, 824)
            property int mode: 1
            property var lens: ({})
            property int overflowLeft: 0
            property int overflowRight: 0
            property int stripExtentPx: 0
            property int scrollDelta: 0
            property real aspect: 1.6
            property var menuModel: []
            property string activated: ""
            property var movedToDesktopCalls: []
            property var movedCalls: []
            property var tabbedCalls: []
            signal changed
            function refreshMenu() {
            }
            function activateNavigationWindow(id) {
                activated = id;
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
            function moveToDesktop(id, index) {
                movedToDesktopCalls = movedToDesktopCalls.concat([
                    {
                        "id": id,
                        "index": index
                    }
                ]);
            }
            function scrollViewByPx(px) {
                scrollDelta += px;
            }
        }
    }
    Component {
        id: stageComponent
        StageOverview {
            width: testCase.width
            height: testCase.height
        }
    }
    Component {
        id: workspacesComponent
        QtObject {
            property int count: 2
            property int activeIndex: 1
            property string activeName: "Develop"
            property var model: [
                {
                    name: "Develop",
                    workspaceId: "develop",
                    isActive: activeIndex === 1
                },
                {
                    name: "Build",
                    workspaceId: "build",
                    isActive: activeIndex === 2
                }
            ]
        }
    }
    function test_workspaceCardsResolveAgainAfterDesktopSwitch() {
        const live = createTemporaryObject(mapComponent, testCase);
        const first = createTemporaryObject(mapComponent, testCase);
        const second = createTemporaryObject(mapComponent, testCase);
        const workspaces = createTemporaryObject(workspacesComponent, testCase);
        // Plain JS state mirrors the C++ factory: it cannot establish a QML
        // dependency on the active desktop inside the mapFor callback.
        const context = {
            current: 0
        };
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: workspaces,
            mapFor: index => index === context.current ? live : (index === 0 ? first : second),
            open: true
        });
        waitForRendering(stage);
        compare(findChild(stage, "stage-workspace-0").map, live);
        compare(findChild(stage, "stage-workspace-1").map, second);
        context.current = 1;
        workspaces.activeIndex = 2;
        compare(findChild(stage, "stage-workspace-0").map, first);
        compare(findChild(stage, "stage-workspace-1").map, live);
    }
    function test_selectionIsSeparateFromActivation() {
        const map = createTemporaryObject(mapComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        stage.forceActiveFocus();
        keyClick(Qt.Key_Right);
        compare(stage.selectedId, "b");
        compare(map.activated, "");
        keyClick(Qt.Key_Return);
        compare(map.activated, "b");
    }
    function test_scrollingIncludesClippedHeadersAndPreservesAspectRatio() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.workArea = Qt.rect(0, 76, 1908, 1532);
        // The top card is partly underneath the desktop bar. Another parked
        // window has a huge offscreen position that must not affect the fit.
        map.windows = [
            {
                windowId: "top",
                x: 44 / 1908,
                y: -76 / 1532,
                w: 1820 / 1908,
                h: 552 / 1532
            },
            {
                windowId: "bottom",
                x: 44 / 1908,
                y: 492 / 1532,
                w: 1820 / 1908,
                h: 924 / 1532
            },
            {
                windowId: "parked",
                offscreen: true,
                x: 0,
                y: 20,
                w: 1,
                h: 1
            }
        ];
        const stage = createTemporaryObject(stageComponent, testCase, {
            width: 1908,
            height: 1608,
            mapFor: () => map
        });
        const top = stage.windowRect(map.windows[0]);
        const bottom = stage.windowRect(map.windows[1]);
        verify(top.y >= stage.previewRect.y);
        verify(bottom.y + bottom.height <= stage.previewRect.y + stage.previewRect.height + 0.001);
        verify(bottom.y > top.y + top.height);
        fuzzyCompare(top.width / 1820, top.height / 552, 0.001);
        fuzzyCompare(bottom.width / 1820, bottom.height / 924, 0.001);
        verify(top.height > 100);
        // The same edge condition on a horizontal strip retains both headers.
        map.windows = [
            {
                windowId: "left",
                x: -0.1,
                y: 0,
                w: 0.6,
                h: 1
            },
            {
                windowId: "right",
                x: 0.51,
                y: 0,
                w: 0.6,
                h: 1
            }
        ];
        const left = stage.windowRect(map.windows[0]), right = stage.windowRect(map.windows[1]);
        verify(left.x >= stage.previewRect.x - 0.001);
        verify(right.x + right.width <= stage.previewRect.x + stage.previewRect.width + 0.001);
    }
    function test_scrollingWindowStripUsesBoundedTitleCards() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.windows = [
            {
                windowId: "long-title",
                appId: "org.kde.konsole",
                title: "~/Projects/phosphor-works/.worktrees/shell-design/libs/phosphor-shell-dashboard - fish — Konsole"
            }
        ];
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        const strip = findChild(stage, "stage-window-list");
        verify(strip.visible);
        const card = strip.itemAtIndex(0);
        verify(card);
        verify(card.row);
        verify(card.width <= 220);
        verify(card.contentItem.clip);
        const footer = findChild(stage, "stage-footer");
        verify(footer.y >= strip.y + strip.height + 12);
    }
    function test_scrollingWindowStripFollowsSelection() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.windows = [];
        for (let i = 0; i < 12; ++i) {
            map.windows.push({
                windowId: "window-" + i,
                appId: "org.kde.konsole",
                title: "Window " + i,
                x: i / 12,
                y: 0,
                w: 0.2,
                h: 1
            });
        }
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        const strip = findChild(stage, "stage-window-list");
        stage.select(11);
        tryCompare(strip, "contentX", strip.contentWidth - strip.width, 1000);
        compare(stage.selectedId, "window-11");
    }
    function test_scrollingSelectionPansTheLiveLensToAnOffscreenWindow() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.stripExtentPx = 1000;
        map.lens = {
            x: 0,
            y: 0,
            w: 0.25,
            h: 1,
            vertical: false
        };
        map.windows = [
            {
                windowId: "visible",
                appId: "org.kde.konsole",
                stripT: 0.05,
                x: 0.05,
                y: 0,
                w: 0.2,
                h: 1,
                offscreen: false
            },
            {
                windowId: "offscreen",
                appId: "org.kde.konsole",
                stripT: 0.82,
                x: 3.28,
                y: 0,
                w: 0.2,
                h: 1,
                offscreen: true
            }
        ];
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        stage.select(1);
        tryCompare(map, "scrollDelta", 695, 1000);
        compare(stage.selectedId, "offscreen");
    }
    function test_desktopCanvasMapsToPreviewAcrossOutputShapes() {
        const map = createTemporaryObject(mapComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map
        });
        for (const size of [[1440, 900], [800, 600], [900, 1440]]) {
            stage.width = size[0];
            stage.height = size[1];
            map.workArea = Qt.rect(0, 76, stage.width, stage.height - 76);
            verify(stage.previewRect.x > 0);
            verify(stage.previewRect.y > 0);
            verify(stage.previewRect.x + stage.previewRect.width < stage.width);
            verify(stage.previewRect.y + stage.previewRect.height < stage.height - 80);
            // A window covering the whole canvas fills the whole preview.
            const area = stage.workArea, canvas = stage.canvas;
            const frame = stage.windowRect({
                x: (canvas.x - area.x) / area.width,
                y: (canvas.y - area.y) / area.height,
                w: canvas.width / area.width,
                h: canvas.height / area.height
            });
            fuzzyCompare(frame.x, stage.previewRect.x, 0.001);
            fuzzyCompare(frame.y, stage.previewRect.y, 0.001);
            fuzzyCompare(frame.width, stage.previewRect.width, 0.001);
            fuzzyCompare(frame.height, stage.previewRect.height, 0.001);
        }
    }
    function findMiniCell(mini, id) {
        for (let i = 0; i < mini.children.length; ++i) {
            if (mini.children[i].cellId === id)
                return mini.children[i];
        }
        return null;
    }
    function test_dragPreviewCellOntoAnotherDesktopCallsMoveToDesktop() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.cells = [
            {
                id: "zone-1",
                windowId: "a",
                title: "Editor",
                appId: "org.kde.kate",
                x: 0,
                y: 0,
                w: 0.5,
                h: 1,
                t: 0.2,
                occupied: true,
                focused: true,
                urgent: false,
                label: "1"
            },
            {
                id: "zone-2",
                windowId: "b",
                title: "Browser",
                appId: "firefox",
                x: 0.5,
                y: 0,
                w: 0.5,
                h: 1,
                t: 0.8,
                occupied: true,
                focused: false,
                urgent: false,
                label: "2"
            }
        ];
        const workspaces = createTemporaryObject(workspacesComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: workspaces,
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);

        const mini = findChild(stage, "stage-preview-miniature");
        const ws0 = findChild(stage, "stage-workspace-0");
        const ws1 = findChild(stage, "stage-workspace-1");
        const ghost = findChild(stage, "stage-drag-ghost");
        verify(mini);
        verify(ws0);
        verify(ws1);
        verify(ghost);
        verify(!ghost.visible);
        // Wait deterministically for the cell geometry and enter scale to settle.
        const leftCell = findMiniCell(mini, "zone-1");
        verify(leftCell);
        tryVerify(() => leftCell.width >= mini.width * 0.45 && leftCell.height >= mini.height * 0.9 && leftCell.scale >= 0.99, 2000);

        // Press inside the left cell of the preview miniature and drag onto workspace 1.
        const startPos = mini.mapToItem(stage, mini.width * 0.25, mini.height * 0.5);
        const targetPos = ws1.mapToItem(stage, ws1.width * 0.5, ws1.height * 0.5);
        mousePress(stage, startPos.x, startPos.y, Qt.LeftButton);
        mouseMove(stage, startPos.x - 24, startPos.y);
        mouseMove(stage, targetPos.x, targetPos.y);
        verify(stage.draggingWindow);
        verify(ghost.visible);
        compare(stage.dropDesktopIndex, 1);
        verify(ws1.dropTarget);
        verify(!ws0.dropTarget);

        mouseRelease(stage, targetPos.x, targetPos.y, Qt.LeftButton);
        compare(map.movedToDesktopCalls.length, 1);
        compare(map.movedToDesktopCalls[0].id, "zone-1");
        compare(map.movedToDesktopCalls[0].index, 1);
        verify(!stage.draggingWindow);
        verify(!ghost.visible);
        compare(stage.dropDesktopIndex, -1);
        verify(!ws1.dropTarget);
    }
    function test_dragScrollingCardOntoAnotherDesktopCallsMoveToDesktop() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.windows = [
            {
                id: "win-1",
                windowId: "win-1",
                title: "Terminal",
                appId: "org.kde.konsole",
                x: 0,
                y: 0,
                w: 0.5,
                h: 1,
                focused: true
            }
        ];
        const workspaces = createTemporaryObject(workspacesComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: workspaces,
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);

        const strip = findChild(stage, "stage-window-list");
        const card = strip.itemAtIndex(0);
        const ws1 = findChild(stage, "stage-workspace-1");
        verify(card);
        verify(card.draggable);

        const startPos = card.mapToItem(stage, card.width * 0.5, card.height * 0.5);
        const targetPos = ws1.mapToItem(stage, ws1.width * 0.5, ws1.height * 0.5);
        mousePress(stage, startPos.x, startPos.y, Qt.LeftButton);
        mouseMove(stage, startPos.x, startPos.y - 30);
        mouseMove(stage, targetPos.x, targetPos.y);
        verify(stage.draggingWindow);
        compare(stage.dropDesktopIndex, 1);
        verify(ws1.dropTarget);

        mouseRelease(stage, targetPos.x, targetPos.y, Qt.LeftButton);
        compare(map.movedToDesktopCalls.length, 1);
        compare(map.movedToDesktopCalls[0].id, "win-1");
        compare(map.movedToDesktopCalls[0].index, 1);
        verify(!stage.draggingWindow);
        compare(stage.dropDesktopIndex, -1);
    }
    function test_dropOnSameDesktopAndCancelAreNoOpsAndResetState() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.cells = [
            {
                id: "zone-1",
                windowId: "a",
                title: "Editor",
                appId: "org.kde.kate",
                x: 0,
                y: 0,
                w: 1,
                h: 1,
                t: 0.2,
                occupied: true,
                focused: true,
                urgent: false,
                label: "1"
            }
        ];
        const workspaces = createTemporaryObject(workspacesComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: workspaces,
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);

        const mini = findChild(stage, "stage-preview-miniature");
        const ws0 = findChild(stage, "stage-workspace-0");
        const ws1 = findChild(stage, "stage-workspace-1");
        const cell = findMiniCell(mini, "zone-1");
        verify(cell);
        tryVerify(() => cell.width >= mini.width * 0.9 && cell.height >= mini.height * 0.9 && cell.scale >= 0.99, 2000);

        // Dropping onto the current desktop does not highlight it and does not move.
        const startPos = mini.mapToItem(stage, mini.width * 0.5, mini.height * 0.5);
        const samePos = ws0.mapToItem(stage, ws0.width * 0.5, ws0.height * 0.5);
        mousePress(stage, startPos.x, startPos.y, Qt.LeftButton);
        mouseMove(stage, startPos.x - 24, startPos.y);
        mouseMove(stage, samePos.x, samePos.y);
        verify(stage.draggingWindow);
        compare(stage.dropDesktopIndex, -1);
        verify(!ws0.dropTarget);
        mouseRelease(stage, samePos.x, samePos.y, Qt.LeftButton);
        compare(map.movedToDesktopCalls.length, 0);
        verify(!stage.draggingWindow);

        // Canceling mid-drag with Escape resets highlight state and stays open.
        let closedCount = 0;
        stage.closeRequested.connect(() => closedCount += 1);
        const otherPos = ws1.mapToItem(stage, ws1.width * 0.5, ws1.height * 0.5);
        mousePress(stage, startPos.x, startPos.y, Qt.LeftButton);
        mouseMove(stage, startPos.x - 24, startPos.y);
        mouseMove(stage, otherPos.x, otherPos.y);
        verify(ws1.dropTarget);
        stage.forceActiveFocus();
        keyClick(Qt.Key_Escape);
        verify(!stage.draggingWindow);
        verify(!ws1.dropTarget);
        compare(stage.dropDesktopIndex, -1);
        compare(closedCount, 0, "Escape cancels the active drag instead of closing Stage");
        // Moving and releasing after cancel must not resurrect or commit the drag.
        mouseMove(stage, otherPos.x + 4, otherPos.y);
        mouseRelease(stage, otherPos.x + 4, otherPos.y, Qt.LeftButton);
        compare(map.movedToDesktopCalls.length, 0);

        // Invalid ids and out-of-range desktop indices do nothing.
        verify(!stage.moveDraggedWindowToDesktop("", "", 1));
        verify(!stage.moveDraggedWindowToDesktop(null, null, 1));
        verify(!stage.moveDraggedWindowToDesktop("zone-1", "a", -1));
        verify(!stage.moveDraggedWindowToDesktop("zone-1", "a", 2));
        verify(!stage.moveDraggedWindowToDesktop("zone-1", "a", 0));
        compare(map.movedToDesktopCalls.length, 0);
    }
    function test_midDragDisappearanceEmptyZoneAndCloseCancelWithoutCommitting() {
        const makeCells = (occupied, includeFirst) => {
            const list = [];
            if (includeFirst) {
                list.push({
                    id: "zone-1",
                    windowId: occupied ? "a" : "",
                    title: occupied ? "Editor" : "",
                    appId: occupied ? "org.kde.kate" : "",
                    x: 0,
                    y: 0,
                    w: 0.5,
                    h: 1,
                    t: 0.2,
                    occupied: occupied,
                    focused: occupied,
                    urgent: false,
                    label: "1"
                });
            }
            list.push({
                id: "zone-2",
                windowId: "b",
                title: "Browser",
                appId: "firefox",
                x: 0.5,
                y: 0,
                w: 0.5,
                h: 1,
                t: 0.8,
                occupied: true,
                focused: !occupied,
                urgent: false,
                label: "2"
            });
            return list;
        };

        // (a) Closing Stage mid-drag over ws1 cancels instead of committing.
        {
            const map = createTemporaryObject(mapComponent, testCase);
            map.cells = makeCells(true, true);
            const workspaces = createTemporaryObject(workspacesComponent, testCase);
            const stage = createTemporaryObject(stageComponent, testCase, {
                workspaces: workspaces,
                mapFor: () => map,
                open: true
            });
            waitForRendering(stage);
            const mini = findChild(stage, "stage-preview-miniature");
            const ws1 = findChild(stage, "stage-workspace-1");
            const leftCell = findMiniCell(mini, "zone-1");
            tryVerify(() => leftCell.width >= mini.width * 0.45 && leftCell.height >= mini.height * 0.9 && leftCell.scale >= 0.99, 2000);

            const startPos = mini.mapToItem(stage, mini.width * 0.25, mini.height * 0.5);
            const targetPos = ws1.mapToItem(stage, ws1.width * 0.5, ws1.height * 0.5);
            mousePress(stage, startPos.x, startPos.y, Qt.LeftButton);
            mouseMove(stage, startPos.x - 24, startPos.y);
            mouseMove(stage, targetPos.x, targetPos.y);
            verify(stage.draggingWindow);
            verify(ws1.dropTarget);

            stage.open = false;
            verify(!stage.draggingWindow);
            verify(!ws1.dropTarget);
            mouseRelease(stage, targetPos.x, targetPos.y, Qt.LeftButton);
            compare(map.movedToDesktopCalls.length, 0);
        }

        // (b) Emptying the dragged zone mid-drag cancels instead of committing.
        {
            const map = createTemporaryObject(mapComponent, testCase);
            map.cells = makeCells(true, true);
            const workspaces = createTemporaryObject(workspacesComponent, testCase);
            const stage = createTemporaryObject(stageComponent, testCase, {
                workspaces: workspaces,
                mapFor: () => map,
                open: true
            });
            waitForRendering(stage);
            const mini = findChild(stage, "stage-preview-miniature");
            const ws1 = findChild(stage, "stage-workspace-1");
            const leftCell = findMiniCell(mini, "zone-1");
            tryVerify(() => leftCell.width >= mini.width * 0.45 && leftCell.height >= mini.height * 0.9 && leftCell.scale >= 0.99, 2000);

            const startPos = mini.mapToItem(stage, mini.width * 0.25, mini.height * 0.5);
            const targetPos = ws1.mapToItem(stage, ws1.width * 0.5, ws1.height * 0.5);
            mousePress(stage, startPos.x, startPos.y, Qt.LeftButton);
            mouseMove(stage, startPos.x - 24, startPos.y);
            mouseMove(stage, targetPos.x, targetPos.y);
            verify(stage.draggingWindow);
            verify(ws1.dropTarget);

            map.cells = makeCells(false, true);
            map.changed();
            verify(!stage.draggingWindow);
            verify(!ws1.dropTarget);
            mouseRelease(stage, targetPos.x, targetPos.y, Qt.LeftButton);
            compare(map.movedToDesktopCalls.length, 0);
        }

        // (c) Removing the dragged cell mid-drag cancels instead of committing.
        {
            const map = createTemporaryObject(mapComponent, testCase);
            map.cells = makeCells(true, true);
            const workspaces = createTemporaryObject(workspacesComponent, testCase);
            const stage = createTemporaryObject(stageComponent, testCase, {
                workspaces: workspaces,
                mapFor: () => map,
                open: true
            });
            waitForRendering(stage);
            const mini = findChild(stage, "stage-preview-miniature");
            const ws1 = findChild(stage, "stage-workspace-1");
            const leftCell = findMiniCell(mini, "zone-1");
            tryVerify(() => leftCell.width >= mini.width * 0.45 && leftCell.height >= mini.height * 0.9 && leftCell.scale >= 0.99, 2000);

            const startPos = mini.mapToItem(stage, mini.width * 0.25, mini.height * 0.5);
            const targetPos = ws1.mapToItem(stage, ws1.width * 0.5, ws1.height * 0.5);
            mousePress(stage, startPos.x, startPos.y, Qt.LeftButton);
            mouseMove(stage, startPos.x - 24, startPos.y);
            mouseMove(stage, targetPos.x, targetPos.y);
            verify(stage.draggingWindow);
            verify(ws1.dropTarget);

            map.cells = makeCells(false, false);
            map.changed();
            verify(!stage.draggingWindow);
            verify(!ws1.dropTarget);
            mouseRelease(stage, targetPos.x, targetPos.y, Qt.LeftButton);
            compare(map.movedToDesktopCalls.length, 0);
        }
    }
    function test_horizontalDragOnOverflowingWindowListReachesFilmstrip() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        const list = [];
        for (let i = 0; i < 12; ++i) {
            list.push({
                id: "win-" + i,
                windowId: "win-" + i,
                title: "Window " + i,
                appId: "org.kde.konsole",
                x: i / 12,
                y: 0,
                w: 0.2,
                h: 1,
                focused: i === 0
            });
        }
        map.windows = list;
        const workspaces = createTemporaryObject(workspacesComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: workspaces,
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);

        const strip = findChild(stage, "stage-window-list");
        verify(strip.contentWidth > strip.width, "window list overflows horizontally");
        const card = strip.itemAtIndex(0);
        const ws1 = findChild(stage, "stage-workspace-1");
        verify(card);
        verify(ws1);

        // Drag purely horizontally left first, then onto ws1, so Flickable would steal if interactive.
        const startPos = card.mapToItem(stage, card.width * 0.5, card.height * 0.5);
        const targetPos = ws1.mapToItem(stage, ws1.width * 0.5, ws1.height * 0.5);
        mousePress(stage, startPos.x, startPos.y, Qt.LeftButton);
        mouseMove(stage, startPos.x - 40, startPos.y);
        mouseMove(stage, targetPos.x, targetPos.y);
        verify(stage.draggingWindow);
        compare(stage.dropDesktopIndex, 1);
        verify(ws1.dropTarget);

        mouseRelease(stage, targetPos.x, targetPos.y, Qt.LeftButton);
        compare(map.movedToDesktopCalls.length, 1);
        compare(map.movedToDesktopCalls[0].id, "win-0");
        compare(map.movedToDesktopCalls[0].index, 1);
        verify(!stage.draggingWindow);
    }
    function test_shiftDropOnScrollingPreviewMiniatureTabsAndPlainDropReorders() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.cells = [
            {
                id: "col-a",
                windowId: "a",
                title: "Editor",
                appId: "org.kde.kate",
                x: 0,
                y: 0,
                w: 0.5,
                h: 1,
                t: 0.2,
                occupied: true,
                focused: true,
                urgent: false,
                label: "1",
                columnIndex: 0
            },
            {
                id: "col-b",
                windowId: "b",
                title: "Browser",
                appId: "firefox",
                x: 0.5,
                y: 0,
                w: 0.5,
                h: 1,
                t: 0.8,
                occupied: true,
                focused: false,
                urgent: false,
                label: "2",
                columnIndex: 1
            }
        ];
        const workspaces = createTemporaryObject(workspacesComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: workspaces,
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);

        const mini = findChild(stage, "stage-preview-miniature");
        const ghost = findChild(stage, "stage-drag-ghost");
        verify(mini !== null && ghost !== null);
        const leftCell = findMiniCell(mini, "col-a");
        const rightCell = findMiniCell(mini, "col-b");
        verify(leftCell !== null && rightCell !== null);
        tryVerify(() => leftCell.width >= mini.width * 0.45 && leftCell.scale >= 0.99 && rightCell.scale >= 0.99, 2000);

        const startPos = mini.mapToItem(stage, mini.width * 0.25, mini.height * 0.5);
        const targetPos = mini.mapToItem(stage, mini.width * 0.75, mini.height * 0.5);

        // Plain drag reorders via moveCell.
        mousePress(stage, startPos.x, startPos.y, Qt.LeftButton, Qt.NoModifier);
        mouseMove(stage, startPos.x + 24, startPos.y, -1, Qt.LeftButton, Qt.NoModifier);
        mouseMove(stage, targetPos.x, targetPos.y, -1, Qt.LeftButton, Qt.NoModifier);
        verify(stage.draggingWindow);
        verify(!mini.dropAsTab);
        mouseRelease(stage, targetPos.x, targetPos.y, Qt.LeftButton, Qt.NoModifier);
        compare(map.movedCalls.length, 1);
        compare(map.movedCalls[0].from, "col-a");
        compare(map.movedCalls[0].to, "col-b");
        compare(map.tabbedCalls.length, 0);

        // Shift-drag activates dropAsTab affordance and commits via tabCell.
        mousePress(stage, startPos.x, startPos.y, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(stage, startPos.x + 24, startPos.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(stage, targetPos.x, targetPos.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        verify(stage.draggingWindow);
        verify(mini.dropAsTab);
        verify(ghost.visible);
        mouseRelease(stage, targetPos.x, targetPos.y, Qt.LeftButton, Qt.ShiftModifier);
        compare(map.tabbedCalls.length, 1);
        compare(map.tabbedCalls[0].from, "col-a");
        compare(map.tabbedCalls[0].to, "col-b");
        compare(map.movedCalls.length, 1);
        verify(!mini.dropAsTab);

        // Mid-drag Shift press with stationary pointer flips dropAsTab on and commits tabCell.
        stage.forceActiveFocus();
        mousePress(stage, startPos.x, startPos.y, Qt.LeftButton, Qt.NoModifier);
        mouseMove(stage, startPos.x + 24, startPos.y, -1, Qt.LeftButton, Qt.NoModifier);
        mouseMove(stage, targetPos.x, targetPos.y, -1, Qt.LeftButton, Qt.NoModifier);
        verify(stage.draggingWindow);
        verify(!mini.dropAsTab);
        keyPress(Qt.Key_Shift);
        verify(mini.dropAsTab);
        mouseRelease(stage, targetPos.x, targetPos.y, Qt.LeftButton, Qt.ShiftModifier);
        keyRelease(Qt.Key_Shift);
        compare(map.tabbedCalls.length, 2);
        compare(map.tabbedCalls[1].from, "col-a");
        compare(map.tabbedCalls[1].to, "col-b");
        verify(!mini.dropAsTab);

        // Mid-drag Shift release with stationary pointer clears dropAsTab and commits moveCell.
        mousePress(stage, startPos.x, startPos.y, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(stage, startPos.x + 24, startPos.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        mouseMove(stage, targetPos.x, targetPos.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        verify(mini.dropAsTab);
        keyRelease(Qt.Key_Shift);
        verify(!mini.dropAsTab);
        mouseRelease(stage, targetPos.x, targetPos.y, Qt.LeftButton, Qt.NoModifier);
        compare(map.movedCalls.length, 2);
        compare(map.tabbedCalls.length, 2);

        // Mid-drag Shift toggle with pointer motion updates dropAsTab cleanly.
        mousePress(stage, startPos.x, startPos.y, Qt.LeftButton, Qt.NoModifier);
        mouseMove(stage, startPos.x + 24, startPos.y, -1, Qt.LeftButton, Qt.NoModifier);
        mouseMove(stage, targetPos.x - 4, targetPos.y, -1, Qt.LeftButton, Qt.NoModifier);
        verify(!mini.dropAsTab);
        mouseMove(stage, targetPos.x, targetPos.y, -1, Qt.LeftButton, Qt.ShiftModifier);
        verify(mini.dropAsTab);
        mouseRelease(stage, targetPos.x, targetPos.y, Qt.LeftButton, Qt.ShiftModifier);
        compare(map.tabbedCalls.length, 3);
    }
}
