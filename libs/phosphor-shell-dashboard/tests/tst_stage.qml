// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import QtTest
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Dashboard
import "../../../tests/qml/FocusChecks.js" as FocusChecks

TestCase {
    id: testCase
    name: "StageOverview"
    when: windowShown
    visible: true
    width: 1440
    height: 900
    Component {
        id: closeSpyComponent
        SignalSpy {
            signalName: "closeRequested"
        }
    }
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
            function placeNavigationWindowInZone(id, zone) {
                cells = cells.map(cell => cell.id === zone ? Object.assign({}, cell, {
                        windowId: id,
                        occupied: true
                    }) : cell);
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
            property int count: model.length
            property int activeIndex: 1
            property string activeName: "Develop"
            property bool canCreateWorkspace: false
            property var switchedCalls: []
            property var createdCalls: []
            property var removedCalls: []
            property var model: [
                {
                    name: "Develop",
                    workspaceId: "develop",
                    isActive: activeIndex === 1,
                    canRemove: false
                },
                {
                    name: "Build",
                    workspaceId: "build",
                    isActive: activeIndex === 2,
                    canRemove: false
                }
            ]
            function switchTo(id) {
                switchedCalls = switchedCalls.concat([id]);
            }
            function createWorkspace(name) {
                createdCalls = createdCalls.concat([name === undefined ? "" : name]);
                return canCreateWorkspace;
            }
            function removeWorkspace(id) {
                removedCalls = removedCalls.concat([id]);
                return true;
            }
        }
    }
    // A compositor can give no list of its workspaces, and the list can come or go later.
    function test_theOverviewTellsWorkspacesOnlyWithAList() {
        const map = createTemporaryObject(mapComponent, testCase);
        const workspaces = createTemporaryObject(workspacesComponent, testCase);
        const listed = workspaces.model;
        workspaces.model = [];
        workspaces.activeIndex = 0;
        workspaces.activeName = "";
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: workspaces,
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        const title = findChild(stage, "stage-title");
        const name = findChild(stage, "stage-workspace-name");
        const section = findChild(stage, "stage-move-section");
        compare(title.text, "TILING");
        verify(!name.visible);
        verify(!section.visible);
        const inspector = section.parent;
        const shortHeight = inspector.implicitHeight;

        workspaces.model = listed;
        workspaces.activeIndex = 2;
        workspaces.activeName = "Build";
        compare(title.text, "WORKSPACE 02 / TILING");
        verify(name.visible);
        compare(name.text, "Build");
        verify(section.visible);
        tryVerify(() => findChild(stage, "stage-move-1") !== null);
        tryVerify(() => inspector.implicitHeight > shortHeight);

        // A list with no current workspace has no number to tell.
        workspaces.activeIndex = 0;
        workspaces.activeName = "";
        compare(title.text, "TILING");
        verify(!name.visible);
        verify(section.visible);

        workspaces.model = [];
        verify(!section.visible);
        tryCompare(inspector, "implicitHeight", shortHeight);
    }
    // The active workspace keeps its accent border when it has keyboard
    // focus, and the focus is the ring outside it, whole inside the list.
    function test_theActiveWorkspaceKeepsItsBorderWithFocus() {
        const map = createTemporaryObject(mapComponent, testCase);
        const workspaces = createTemporaryObject(workspacesComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: workspaces,
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        const card = findChild(stage, "stage-workspace-0");
        verify(card.isActive);
        const background = card.background;
        verify(Qt.colorEqual(background.border.color, Appearance.accent));
        // The card keeps the width of the column.
        compare(background.width, stage.sideWidth);
        // The miniature of the workspace sits on the recess, and its cursor
        // and urgent edges start with that ground.
        const minis = FocusChecks.itemsUnder(card, node => node.selectedCellId !== undefined && node.ground !== undefined);
        compare(minis.length, 1);
        verify(Qt.colorEqual(minis[0].parent.color, Appearance.recess));
        verify(Qt.colorEqual(minis[0].ground, minis[0].parent.color), "the ground is " + minis[0].ground);
        // The preview sits on the dimmed backdrop, which is the recess.
        verify(Qt.colorEqual(findChild(stage, "stage-preview-miniature").ground, Appearance.recess));
        let ring = null;
        for (let i = 0; i < background.children.length; ++i) {
            if (background.children[i].target === card)
                ring = background.children[i];
        }
        verify(ring !== null && !ring.visible);
        card.forceActiveFocus(Qt.TabFocusReason);
        verify(card.visualFocus);
        // The border has a Behavior: give it time to run.
        wait(400);
        verify(Qt.colorEqual(background.border.color, Appearance.accent), "the focus changed the border to " + background.border.color);
        verify(ring.visible);
        const list = card.ListView.view;
        const p = ring.mapToItem(list, 0, 0);
        verify(p.x >= 0 && p.y >= 0 && p.x + ring.width <= list.width, "the ring is at " + p.x + ", " + p.y);
    }
    // The active card keeps its edge below the pointer.
    function test_theWorkspaceCardsShowThePointer() {
        const map = createTemporaryObject(mapComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: createTemporaryObject(workspacesComponent, testCase),
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        for (const name of ["stage-workspace-0", "stage-workspace-1"]) {
            const card = findChild(stage, name);
            const shown = !card.isActive;
            compare(shown, name === "stage-workspace-1", "the first workspace is active");
            const cover = findChild(card, "stageWorkspaceHover");
            card.hoverEnabled = true;
            mouseMove(stage, stage.width - 1, stage.height - 1);
            tryVerify(() => cover.color.a === 0);
            const edge = card.background.border.color;
            mouseMove(card, card.width / 2, card.height / 2);
            tryCompare(card, "hovered", true);
            compare(cover.shown, shown);
            if (shown)
                tryVerify(() => Qt.colorEqual(cover.color, Design.Theme.hover));
            verify(Qt.colorEqual(card.background.border.color, edge));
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
    // The overview is the Tab stop of the window list, so a screen reader
    // names it: a list of windows that tells the title of the selection.
    function test_theOverviewIsANamedListForAScreenReader() {
        const map = createTemporaryObject(mapComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        compare(stage.Accessible.role, Accessible.List);
        compare(stage.Accessible.name, "Windows");
        stage.select(1);
        compare(stage.selectedId, "b");
        compare(stage.Accessible.description, "Browser");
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
    function test_surfaceEffectsReceivesBarCutoutWithNoWindowHoles() {
        const calls = [];
        const effects = {
            setOverviewRegions: (item, bar, preview, windows, radius) => {
                calls.push({
                    item: item,
                    bar: bar,
                    preview: preview,
                    windows: windows,
                    radius: radius
                });
                return true;
            }
        };
        const map = createTemporaryObject(mapComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map,
            surfaceEffects: effects,
            open: true
        });
        waitForRendering(stage);
        tryVerify(() => calls.length > 0, 1000);
        const last = calls[calls.length - 1];
        compare(last.item, stage);
        verify(last.bar.width > 0 && last.bar.height > 0);
        compare(last.preview.width, 0);
        compare(last.preview.height, 0);
        compare(last.windows.length, 0);

        // Height-only resize still triggers refreshSurface when bar sits at the top.
        const countBeforeResize = calls.length;
        stage.height = stage.height - 60;
        tryVerify(() => calls.length > countBeforeResize, 1000);
        const afterResize = calls[calls.length - 1];
        compare(afterResize.preview.width, 0);
        compare(afterResize.windows.length, 0);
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
        // The card, inside a cell with the room of its focus ring.
        verify(card.background.width <= 220);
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
    function test_theCursorRingShowsWholeAtEachEndOfTheStrip() {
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
        // On open, the selection has no ring.
        tryVerify(() => strip.itemAtIndex(0) !== null);
        verify(!findChild(strip.itemAtIndex(0), "card-focus-ring").visible, "no ring on open");
        verify(strip.itemAtIndex(0).selected);
        stage.forceActiveFocus();
        for (const index of [0, 11]) {
            keyClick(index === 0 ? Qt.Key_Home : Qt.Key_End);
            tryCompare(stage, "selectedIndex", index);
            tryVerify(() => strip.itemAtIndex(index) !== null, 1000, "card " + index + " is made");
            const card = strip.itemAtIndex(index);
            const ring = findChild(card, "card-focus-ring");
            verify(ring !== null);
            tryVerify(() => ring.visible, 1000, "the ring of card " + index + " shows: cursor " + card.cursor);
            tryVerify(() => FocusChecks.ringInside(ring, strip), 1000, "the ring of card " + index + " is inside the strip");
        }
        // A click on a card after the keys ends the cursor of the keyboard.
        const clicked = strip.itemAtIndex(11);
        mouseClick(clicked);
        tryCompare(stage, "selectedIndex", 11);
        verify(!findChild(clicked, "card-focus-ring").visible, "no ring after a click that follows a key");
        verify(clicked.selected);
        // A click on a cell of the preview does the same.
        stage.forceActiveFocus();
        keyClick(Qt.Key_Home);
        tryVerify(() => findChild(strip.itemAtIndex(0), "card-focus-ring").visible);
        map.cells = [
            {
                id: "cell-0",
                windowId: "window-0"
            }
        ];
        const preview = findChild(stage, "stage-preview-miniature");
        preview.cellClicked("cell-0");
        verify(!findChild(strip.itemAtIndex(0), "card-focus-ring").visible, "no ring after a click on a cell");
    }
    // The window cards are one Tab stop. After an arrow key, Tab to another
    // control of the stage hides the cursor ring: only one ring shows. A
    // click on a card gives the card no focus, and the arrow keys still move
    // the cursor.
    function test_tabToAnotherControlLeavesOneRing() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.windows = [];
        for (let i = 0; i < 3; ++i)
            map.windows.push({
                windowId: "window-" + i,
                appId: "org.kde.konsole",
                title: "Window " + i,
                x: i / 3,
                y: 0,
                w: 0.3,
                h: 1
            });
        const workspaces = createTemporaryObject(workspacesComponent, testCase, {
            model: [
                {
                    name: "Develop",
                    workspaceId: "develop",
                    isActive: true,
                    canRemove: false
                }
            ]
        });
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: workspaces,
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        const strip = findChild(stage, "stage-window-list");
        tryVerify(() => strip.itemAtIndex(2) !== null);
        const ringOf = i => findChild(strip.itemAtIndex(i), "card-focus-ring");
        mouseClick(strip.itemAtIndex(1));
        tryCompare(stage, "selectedIndex", 1);
        verify(!strip.itemAtIndex(1).activeFocus, "a click gives the card no focus");
        keyClick(Qt.Key_Right);
        tryCompare(stage, "selectedIndex", 2);
        verify(ringOf(2).visible, "the arrow key after a click moves the cursor");
        keyClick(Qt.Key_Tab);
        const focused = stage.Window.activeFocusItem;
        verify(focused !== stage && focused !== null, "Tab moves the focus to another control");
        verify(!ringOf(2).visible, "the cursor ring hides when the focus is on another control");
        const shown = FocusChecks.itemsUnder(stage, node => node.objectName === "card-focus-ring" && node.visible);
        compare(shown.length, 0);
        // The window list is one Tab stop: Tab comes back to it, and its
        // cursor shows the ring again.
        let steps = 0;
        while (!stage.activeFocus && steps < 30) {
            keyClick(Qt.Key_Tab);
            ++steps;
        }
        verify(stage.activeFocus, "Tab comes back to the window list");
        verify(ringOf(2).visible, "the cursor shows its ring after Tab");
        compare(FocusChecks.itemsUnder(stage, node => node.objectName === "card-focus-ring" && node.visible).length, 1);
    }
    // The room of the rings is outside the cards of the window list: the
    // cards keep their places, 8 px below the preview and 48 px high, and the
    // footer stays 20 px below them.
    function test_theCardsOfTheWindowListKeepTheirPlaces() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.windows = [
            {
                windowId: "one",
                appId: "org.kde.konsole",
                title: "One"
            }
        ];
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        const strip = findChild(stage, "stage-window-list");
        tryVerify(() => strip.itemAtIndex(0) !== null);
        const card = strip.itemAtIndex(0);
        const p = card.background.mapToItem(stage, 0, 0);
        fuzzyCompare(p.x, stage.previewRect.x, 0.5);
        fuzzyCompare(p.y, stage.previewRect.y + stage.previewRect.height + 8, 0.5);
        compare(card.background.height, 48);
        const footer = findChild(stage, "stage-footer");
        verify(footer.y >= p.y + 48 + 20 - 0.5 || footer.y === stage.height - 32, "the footer is below the cards");
    }
    // The clips of the window list and of the inspector reach one ring room
    // past the content. Their scroll bars keep their places: the bar of the
    // list spans the cards and ends 8 px below them, and the bar of the
    // inspector is at the edge of its controls.
    function test_theScrollBarsKeepTheirPlaces() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        const room = Design.Metrics.focusOffset;
        const strip = findChild(stage, "stage-window-list");
        const stripBar = strip.ScrollBar.horizontal;
        const s = stripBar.mapToItem(stage, 0, 0);
        fuzzyCompare(s.x, stage.previewRect.x, 0.5);
        fuzzyCompare(stripBar.width, stage.previewRect.width, 0.5);
        fuzzyCompare(s.y + stripBar.height, stage.previewRect.y + stage.previewRect.height + 8 + 56, 0.5);
        const inspector = findChild(stage, "stage-inspector");
        const inspectorBar = inspector.ScrollBar.vertical;
        const i = inspectorBar.mapToItem(inspector, 0, 0);
        fuzzyCompare(i.x + inspectorBar.width, inspector.width - room, 0.5);
        fuzzyCompare(i.y, 0, 0.5);
        fuzzyCompare(inspectorBar.height, inspector.height - room, 0.5);
    }
    // The controls of the inspector show their whole rings in its clip, and
    // keep their places: 20 px in from the edge of the inspector.
    function test_theInspectorShowsWholeRings() {
        const map = createTemporaryObject(mapComponent, testCase);
        const workspaces = createTemporaryObject(workspacesComponent, testCase, {
            activeIndex: 2
        });
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: workspaces,
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        const clip = findChild(stage, "stage-inspector");
        const surface = findChild(stage, "stage-inspector-surface");
        const combo = findChild(stage, "stage-placement");
        const move = findChild(stage, "stage-move-0");
        verify(clip && surface && combo && move);
        fuzzyCompare(combo.mapToItem(surface, 0, 0).x, 20, 0.5);
        fuzzyCompare(move.mapToItem(surface, 0, 0).x, 20, 0.5);
        for (const control of [combo, move]) {
            control.forceActiveFocus(Qt.TabFocusReason);
            const rings = FocusChecks.itemsUnder(control, node => node !== control && node.target === control && node.border !== undefined);
            compare(rings.length, 1);
            verify(rings[0].visible, "Tab shows the ring of " + control.objectName);
            verify(FocusChecks.ringInside(rings[0], clip), "the ring of " + control.objectName + " is inside the clip");
        }
    }
    // A button of a zone shows its whole number, also one with two digits.
    function test_theZoneButtonsShowTheirWholeNumbers() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 0;
        map.cells = [9, 10, 12, 20].map(number => ({
                    id: "zone-" + number,
                    zoneNumber: number
                }));
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        for (const number of [9, 10, 12, 20]) {
            const button = findChild(stage, "stage-zone-" + number);
            verify(button);
            verify(button.contentItem.implicitWidth <= button.availableWidth, "the number " + number + " is not cut");
        }
    }
    // The keyboard cursor stays when its window goes while the overview has
    // the focus: the next window takes the cursor and its ring.
    function test_theCursorStaysWhenItsWindowGoes() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        const windows = [];
        for (let i = 0; i < 3; ++i)
            windows.push({
                windowId: "window-" + i,
                appId: "org.kde.konsole",
                title: "Window " + i,
                focused: i === 0
            });
        map.windows = windows;
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        const shownRings = () => FocusChecks.itemsUnder(stage, node => node.objectName === "card-focus-ring" && node.visible).length;
        stage.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        tryCompare(stage, "selectedId", "window-1");
        tryVerify(() => shownRings() === 1, 2000, "the cursor shows its ring");
        map.windows = windows.filter(w => w.windowId !== "window-1");
        verify(stage.activeFocus);
        tryVerify(() => shownRings() === 1, 2000, "one card shows the ring after its window goes");
        // Every window goes, and two come back: the cursor of the keyboard
        // stays, with its ring.
        map.windows = [];
        compare(stage.selectedId, "");
        map.windows = windows.filter(w => w.windowId !== "window-0");
        verify(stage.activeFocus);
        tryVerify(() => shownRings() === 1, 2000, "one card shows the ring after the windows come back");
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
    // The overview checks its selection when its windows have a value, not
    // while it is made.
    function test_theOverviewIsMadeWithNoTypeError() {
        failOnWarning(/TypeError/);
        const map = createTemporaryObject(mapComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map
        });
        verify(stage);
        compare(stage.selectedId, "a", "the focused window is the selection");
    }
    function test_previewBoundsStayInsideAcrossOutputShapes() {
        const map = createTemporaryObject(mapComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map
        });
        for (const size of [[1440, 900], [800, 600], [900, 1440]]) {
            stage.width = size[0];
            stage.height = size[1];
            verify(stage.previewRect.x > 0);
            verify(stage.previewRect.y > 0);
            verify(stage.previewRect.x + stage.previewRect.width < stage.width);
            verify(stage.previewRect.y + stage.previewRect.height < stage.height - 80);
        }
    }
    function findMiniCell(mini, id) {
        for (let i = 0; i < mini.children.length; ++i) {
            if (mini.children[i].cellId === id)
                return mini.children[i];
        }
        return null;
    }
    // The hint of the overview promises it, with no word about the mode.
    function test_aDoubleClickInThePreviewOpensTheWindow_data() {
        return [
            {
                tag: "snapping",
                mode: 0
            },
            {
                tag: "tiling",
                mode: 1
            },
            {
                tag: "scrolling",
                mode: 2
            }
        ];
    }
    // QtTest puts 500 ms between the mouse clicks, also in mouseDoubleClickSequence(), so a TapHandler
    // never gets a double-click. A touch has the real time, and the same handler takes it.
    function doubleTap(item, x, y) {
        for (let i = 0; i < 2; ++i) {
            const touch = touchEvent(item);
            touch.press(1, item, x, y).commit();
            touch.release(1, item, x, y).commit();
        }
    }
    function test_aDoubleClickInThePreviewOpensTheWindow(data) {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = data.mode;
        const cell = (id, windowId, x) => ({
                    id: id,
                    windowId: windowId,
                    title: windowId,
                    appId: "",
                    x: x,
                    y: 0,
                    w: 0.5,
                    h: 1,
                    t: 0.5,
                    occupied: windowId !== "",
                    focused: false,
                    urgent: false,
                    label: id
                });
        map.cells = [cell("zone-1", "", 0), cell("zone-2", "b", 0.5)];
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);
        const mini = findChild(stage, "stage-preview-miniature");
        const right = findMiniCell(mini, "zone-2");
        verify(right);
        tryVerify(() => right.width >= mini.width * 0.45 && right.scale >= 0.99, 2000);
        const spy = createTemporaryObject(closeSpyComponent, testCase, {
            target: stage
        });

        // The first click puts the selected window in the empty zone. The overview stays open.
        doubleTap(mini, mini.width * 0.25, mini.height * 0.5);
        compare(map.cells[0].windowId, "a");
        compare(map.activated, "");
        compare(spy.count, 0);

        const at = Qt.point(mini.width * 0.75, mini.height * 0.5);
        mouseClick(mini, at.x, at.y);
        compare(stage.selectedId, "b");
        compare(map.activated, "", "one click only selects");
        doubleTap(mini, at.x, at.y);
        compare(map.activated, "b");
        compare(spy.count, 1);
    }
    // The strip must not move the window away between the two clicks. It must not move at all
    // when the window opens, or when the overview closes, in that time.
    function test_theStripMovesAfterTheTimeOfADoubleClick_data() {
        return [
            {
                tag: "one click"
            },
            {
                tag: "open"
            },
            {
                tag: "close"
            },
            {
                tag: "workspace"
            },
            {
                tag: "drag"
            },
            {
                tag: "quick drag"
            },
            {
                tag: "second press"
            }
        ];
    }
    function test_theStripMovesAfterTheTimeOfADoubleClick(data) {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.stripExtentPx = 3000;
        map.lens = {
            x: 0.4,
            w: 0.3
        };
        map.windows = [
            {
                id: "a",
                windowId: "a",
                title: "Editor",
                focused: true,
                stripT: 0.45,
                w: 0.5
            },
            {
                id: "b",
                windowId: "b",
                title: "Browser",
                stripT: 0.3,
                w: 0.5
            }
        ];
        map.cells = [
            {
                id: "column-b",
                windowId: "b",
                title: "Browser",
                appId: "",
                x: 0,
                y: 0,
                w: 0.5,
                h: 1,
                t: 0.5,
                occupied: true,
                focused: false,
                urgent: false,
                label: "b"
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
        const cell = findMiniCell(mini, "column-b");
        tryVerify(() => cell.width >= mini.width * 0.45 && cell.scale >= 0.99, 2000);
        map.scrollDelta = 0;
        mouseClick(mini, mini.width * 0.25, mini.height * 0.5);
        compare(stage.selectedId, "b");
        wait(50);
        compare(map.scrollDelta, 0, "the strip waits for the second click");
        if (data.tag !== "one click") {
            if (data.tag === "open")
                stage.openSelected();
            else if (data.tag === "close")
                stage.open = false;
            else if (data.tag === "workspace")
                workspaces.activeIndex = 2;
            else if (data.tag === "second press")
                mousePress(mini, mini.width * 0.25, mini.height * 0.5);
            else {
                stage.startWindowDrag("column-b", "b", "Browser", "red", 10, 10);
                if (data.tag === "quick drag")
                    stage.cancelWindowDrag();
            }
            wait(Application.styleHints.mouseDoubleClickInterval + 100);
            compare(map.scrollDelta, 0, "the strip stays");
            if (data.tag === "second press") {
                compare(mini.pressedCellId, "column-b");
                map.cells = [];
                map.changed();
                tryCompare(mini, "pressedCellId", "", 2000, "the window closed under the button");
            }
            if (data.tag === "second press")
                mouseRelease(mini, mini.width * 0.25, mini.height * 0.5);
            return;
        }
        tryVerify(() => map.scrollDelta !== 0, 2000, "the strip shows the selected window");
    }
    // The windows can change while the overview fades out.
    function test_theStripStaysBehindAClosedOverview() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.stripExtentPx = 3000;
        map.lens = {
            x: 0.4,
            w: 0.3
        };
        const off = {
            id: "b",
            windowId: "b",
            title: "Browser",
            stripT: 0.8,
            w: 0.15
        };
        map.windows = [off];
        const stage = createTemporaryObject(stageComponent, testCase, {
            mapFor: () => map,
            open: true
        });
        stage.selectedId = "b";
        wait(0);
        stage.open = false;
        map.scrollDelta = 0;
        map.windows = [
            {
                id: "c",
                windowId: "c",
                title: "New",
                stripT: 0.45,
                w: 0.5
            },
            off];
        compare(stage.selectedIndex, 1);
        wait(50);
        compare(map.scrollDelta, 0);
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
    function test_filmstripAddAndRemoveButtonsAreCapabilityGatedAndAccessible() {
        const map = createTemporaryObject(mapComponent, testCase);
        const workspaces = createTemporaryObject(workspacesComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: workspaces,
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);

        const addButton = findChild(stage, "stage-add-workspace");
        const remove0 = findChild(stage, "stage-remove-workspace-0");
        const remove1 = findChild(stage, "stage-remove-workspace-1");
        verify(addButton);
        verify(remove0);
        verify(remove1);
        verify(!addButton.visible);
        verify(!addButton.enabled);
        verify(!remove0.visible);
        verify(!remove1.visible);

        // Enable workspace creation and removal on the second workspace only.
        workspaces.canCreateWorkspace = true;
        workspaces.model = [
            {
                name: "Develop",
                workspaceId: "develop",
                isActive: true,
                canRemove: false
            },
            {
                name: "Build",
                workspaceId: "build",
                isActive: false,
                canRemove: true
            }
        ];
        waitForRendering(stage);

        const nextRemove0 = findChild(stage, "stage-remove-workspace-0");
        const nextRemove1 = findChild(stage, "stage-remove-workspace-1");
        const ws1 = findChild(stage, "stage-workspace-1");
        verify(addButton.visible);
        verify(addButton.enabled);
        compare(addButton.Accessible.role, Accessible.Button);
        compare(addButton.Accessible.name, "New workspace");
        verify(!nextRemove0.visible);
        verify(nextRemove1.visible);
        verify(nextRemove1.enabled);
        compare(nextRemove1.Accessible.role, Accessible.Button);
        compare(nextRemove1.Accessible.name, "Remove Build");

        // Clicking the add button requests creating a workspace.
        mouseClick(addButton, addButton.width * 0.5, addButton.height * 0.5, Qt.LeftButton);
        compare(workspaces.createdCalls.length, 1);

        // Clicking the remove button removes that workspace without switching to it.
        mouseClick(nextRemove1, nextRemove1.width * 0.5, nextRemove1.height * 0.5, Qt.LeftButton);
        compare(workspaces.removedCalls, ["build"]);
        compare(workspaces.switchedCalls.length, 0);

        // Clicking the workspace card body still switches to it.
        mouseClick(ws1, ws1.width * 0.5, ws1.height * 0.5, Qt.LeftButton);
        compare(workspaces.switchedCalls, ["build"]);
    }
    function test_dragOntoFilmstripStillWorksWhenCreateAndRemoveEnabled() {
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
            }
        ];
        const workspaces = createTemporaryObject(workspacesComponent, testCase, {
            canCreateWorkspace: true,
            model: [
                {
                    name: "Develop",
                    workspaceId: "develop",
                    isActive: true,
                    canRemove: true
                },
                {
                    name: "Build",
                    workspaceId: "build",
                    isActive: false,
                    canRemove: true
                }
            ]
        });
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: workspaces,
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);

        const mini = findChild(stage, "stage-preview-miniature");
        const ws1 = findChild(stage, "stage-workspace-1");
        const addButton = findChild(stage, "stage-add-workspace");
        const remove1 = findChild(stage, "stage-remove-workspace-1");
        const leftCell = findMiniCell(mini, "zone-1");
        verify(leftCell);
        tryVerify(() => leftCell.width >= mini.width * 0.45 && leftCell.height >= mini.height * 0.9 && leftCell.scale >= 0.99, 2000);

        const startPos = mini.mapToItem(stage, mini.width * 0.25, mini.height * 0.5);
        const targetPos = ws1.mapToItem(stage, ws1.width * 0.5, ws1.height * 0.5);
        mousePress(stage, startPos.x, startPos.y, Qt.LeftButton);
        mouseMove(stage, startPos.x - 24, startPos.y);
        mouseMove(stage, targetPos.x, targetPos.y);
        verify(stage.draggingWindow);
        verify(!addButton.enabled);
        verify(!remove1.enabled);
        compare(stage.dropDesktopIndex, 1);
        verify(ws1.dropTarget);

        mouseRelease(stage, targetPos.x, targetPos.y, Qt.LeftButton);
        compare(map.movedToDesktopCalls.length, 1);
        compare(map.movedToDesktopCalls[0].id, "zone-1");
        compare(map.movedToDesktopCalls[0].index, 1);
        compare(workspaces.removedCalls.length, 0);
        verify(addButton.enabled);
        verify(remove1.enabled);

        // Dropping directly over the remove button's rect moves the window without removing the workspace.
        const removePos = remove1.mapToItem(stage, remove1.width * 0.5, remove1.height * 0.5);
        mousePress(stage, startPos.x, startPos.y, Qt.LeftButton);
        mouseMove(stage, startPos.x - 24, startPos.y);
        mouseMove(stage, removePos.x, removePos.y);
        verify(stage.draggingWindow);
        compare(stage.dropDesktopIndex, 1);
        mouseRelease(stage, removePos.x, removePos.y, Qt.LeftButton);
        compare(map.movedToDesktopCalls.length, 2);
        compare(map.movedToDesktopCalls[1].index, 1);
        compare(workspaces.removedCalls.length, 0);
    }
    function test_filmstripKeyboardActivationDoesNotCloseStage() {
        const map = createTemporaryObject(mapComponent, testCase);
        const workspaces = createTemporaryObject(workspacesComponent, testCase, {
            canCreateWorkspace: true,
            model: [
                {
                    name: "Develop",
                    workspaceId: "develop",
                    isActive: true,
                    canRemove: false
                },
                {
                    name: "Build",
                    workspaceId: "build",
                    isActive: false,
                    canRemove: true
                }
            ]
        });
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: workspaces,
            mapFor: () => map,
            open: true
        });
        waitForRendering(stage);

        let closedCount = 0;
        stage.closeRequested.connect(() => closedCount += 1);

        const addButton = findChild(stage, "stage-add-workspace");
        const remove1 = findChild(stage, "stage-remove-workspace-1");
        const ws1 = findChild(stage, "stage-workspace-1");
        verify(addButton);
        verify(remove1);
        verify(ws1);

        // Return and Space on addWorkspaceButton create a workspace without closing Stage.
        addButton.forceActiveFocus(Qt.TabFocusReason);
        verify(addButton.visualFocus);
        keyClick(Qt.Key_Return);
        compare(workspaces.createdCalls.length, 1);
        keyClick(Qt.Key_Space);
        compare(workspaces.createdCalls.length, 2);

        // Return and Space on removeWorkspaceButton remove the workspace without closing Stage or switching.
        remove1.forceActiveFocus(Qt.TabFocusReason);
        verify(remove1.visualFocus);
        keyClick(Qt.Key_Return);
        compare(workspaces.removedCalls, ["build"]);
        keyClick(Qt.Key_Space);
        compare(workspaces.removedCalls, ["build", "build"]);
        compare(workspaces.switchedCalls.length, 0);

        // Return and Space on a workspace card switch workspaces without closing Stage.
        ws1.forceActiveFocus(Qt.TabFocusReason);
        verify(ws1.visualFocus);
        keyClick(Qt.Key_Return);
        compare(workspaces.switchedCalls, ["build"]);
        keyClick(Qt.Key_Space);
        compare(workspaces.switchedCalls, ["build", "build"]);

        compare(map.activated, "");
        compare(closedCount, 0);
    }
    Component {
        id: backdropComponent
        StageBackdrop {
            width: 400
            height: 300
            bar: Qt.rect(100, 20, 200, 40)
            radius: 10
            tint: Qt.rgba(0, 0, 1, 1)
        }
    }
    Component {
        id: framedBackdropComponent
        Item {
            width: 300
            height: 200
            property alias backdrop: inner
            StageBackdrop {
                id: inner
                x: 50
                y: 50
                width: 200
                height: 100
                // The bar reaches 40 px past the right edge of the backdrop.
                bar: Qt.rect(120, 20, 120, 40)
                radius: 0
                tint: Qt.rgba(0, 0, 1, 1)
            }
        }
    }
    function test_backdropPaintsNothingOutsideItself() {
        const frame = createTemporaryObject(framedBackdropComponent, testCase);
        verify(frame);
        waitForRendering(frame);
        const image = grabImage(frame);
        compare(image.pixel(60, 60), Qt.rgba(0, 0, 1, 1));
        // Inside the backdrop the bar is clear.
        verify(!Qt.colorEqual(image.pixel(200, 90), Qt.rgba(0, 0, 1, 1)));
        // Outside the backdrop the bar is not tinted, and neither is anything else.
        verify(!Qt.colorEqual(image.pixel(270, 90), Qt.rgba(0, 0, 1, 1)));
        verify(!Qt.colorEqual(image.pixel(20, 20), Qt.rgba(0, 0, 1, 1)));
    }
    function test_backdropHoldsNoImageOfItsSizeAndKeepsTheBarClear() {
        const backdrop = createTemporaryObject(backdropComponent, testCase);
        verify(backdrop);
        // A Canvas has a canvasSize, and an image of that size behind it. The
        // backdrop fills the screen, so it must not be one.
        compare(typeof backdrop.canvasSize, "undefined");
        waitForRendering(backdrop);
        const image = grabImage(backdrop);
        // The tint everywhere but in the bar cutout.
        compare(image.pixel(20, 150), Qt.rgba(0, 0, 1, 1));
        compare(image.pixel(380, 280), Qt.rgba(0, 0, 1, 1));
        // The cutout shows what is behind the backdrop, so it is not the tint.
        // (The grab of the software renderer has an opaque ground, so the
        // test compares the color and not the alpha.)
        verify(!Qt.colorEqual(image.pixel(200, 40), Qt.rgba(0, 0, 1, 1)));
        verify(!Qt.colorEqual(image.pixel(112, 30), Qt.rgba(0, 0, 1, 1)));
        // The corner of the cutout is round: its outermost pixel keeps the tint.
        compare(image.pixel(100, 20), Qt.rgba(0, 0, 1, 1));
        // No bar: the tint covers everything.
        backdrop.bar = Qt.rect(0, 0, 0, 0);
        waitForRendering(backdrop);
        compare(grabImage(backdrop).pixel(200, 40), Qt.rgba(0, 0, 1, 1));
    }
    function test_stageOverviewGatesLivePreviewsOnOpenAndWiresOutputThumbnail() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 1;
        map.cells = [
            {
                id: "a",
                windowId: "org.example.editor|view-1",
                appId: "org.example.editor",
                iconName: "document-edit",
                title: "Editor",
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
        const workspaces = createTemporaryObject(workspacesComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            workspaces: workspaces,
            mapFor: () => map,
            screenName: "DP-1",
            open: false
        });
        waitForRendering(stage);
        const mini = findChild(stage, "stage-preview-miniature");
        verify(mini !== null);
        verify(!mini.livePreviews);

        stage.open = true;
        waitForRendering(stage);
        verify(mini.livePreviews);

        const activeOutputThumb = findChild(stage, "stage-workspace-output-thumbnail-0");
        const inactiveOutputThumb = findChild(stage, "stage-workspace-output-thumbnail-1");
        verify(activeOutputThumb !== null);
        verify(inactiveOutputThumb !== null);
        compare(activeOutputThumb.screenName, "DP-1");
        verify(activeOutputThumb.active);
        verify(!activeOutputThumb.hasFrame);
        compare(inactiveOutputThumb.screenName, "");
        verify(!inactiveOutputThumb.active);

        stage.open = false;
        verify(!mini.livePreviews);
        verify(!activeOutputThumb.active);
    }
}
