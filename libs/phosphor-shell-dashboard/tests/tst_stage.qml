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
        id: windowComponent
        Window {
            width: 100
            height: 100
            visible: true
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
            property string activatedCell: ""
            property var modeCalls: []
            property var movedToDesktopCalls: []
            property var movedCalls: []
            property var tabbedCalls: []
            signal changed
            function refreshMenu() {
            }
            function setPlacementMode(next) {
                modeCalls = modeCalls.concat([next]);
            }
            function activate(id) {
                activatedCell = id;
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
            function moveNavigationWindowToDesktop(id, index) {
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
        id: refusingMapComponent
        QtObject {
            property var windows: []
            property var cells: []
            property int mode: 0
            property real aspect: 1.6
            property string modeFault: "screen_off"
            property int refusedMode: 2
            signal changed
            function clearModeFault() {
                modeFault = "";
                refusedMode = -1;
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
    Component {
        id: namedWorkspacesComponent
        QtObject {
            property int count: 2
            property int activeIndex: 1
            property var entries: [
                {
                    name: ""
                },
                {
                    name: "Mail"
                }
            ]
            property var model: [
                {
                    name: "Desktop 1",
                    workspaceId: "1",
                    isActive: true,
                    canRemove: false
                },
                {
                    name: "Mail",
                    workspaceId: "2",
                    isActive: false,
                    canRemove: false
                }
            ]
        }
    }
    // Two windows side by side. An empty `windowId` is an empty zone.
    function halves(first, second) {
        return [first, second].map((windowId, at) => ({
                    id: "zone-" + (at + 1),
                    zoneNumber: at + 1,
                    windowId: windowId,
                    title: windowId === "a" ? "Editor" : windowId === "b" ? "Browser" : "",
                    appId: "",
                    x: at / 2,
                    y: 0,
                    w: 0.5,
                    h: 1,
                    occupied: windowId !== "",
                    focused: false,
                    urgent: false,
                    label: String(at + 1)
                }));
    }
    // A strip with one window in each column. A window has the half of the screen.
    function strip(ids, first) {
        return ids.map((id, at) => ({
                    id: id,
                    windowId: id,
                    title: "Window " + id,
                    appId: "",
                    x: (first ?? 0) + at / 2,
                    y: 0,
                    w: 0.5,
                    h: 1,
                    columnIndex: at,
                    focused: at === 0
                }));
    }
    function makeStage(map, more) {
        const stage = createTemporaryObject(stageComponent, testCase, Object.assign({
            workspaces: createTemporaryObject(workspacesComponent, testCase),
            mapFor: () => map,
            open: true
        }, more ?? {}));
        waitForRendering(stage);
        tryCompare(findChild(stage, "stage-screen"), "animated", true);
        return stage;
    }
    // The places of the screen, when they stand still.
    function placesOf(stage) {
        return FocusChecks.itemsUnder(findChild(stage, "stage-screen"), node => node.objectName === "stage-window");
    }
    function placeOf(stage, windowId) {
        const item = placesOf(stage).find(place => place.windowId === windowId) ?? null;
        if (item)
            tryVerify(() => Math.abs(item.x - item.frame.x) < 1 && Math.abs(item.width - item.frame.width) < 1, 3000);
        return item;
    }
    function zoneOf(stage, number) {
        return placesOf(stage).find(place => place.number === String(number)) ?? null;
    }
    function centerOf(item, stage) {
        return item.mapToItem(stage, item.width / 2, item.height / 2);
    }
    function dragTo(stage, from, to, modifiers) {
        mousePress(stage, from.x, from.y, Qt.LeftButton, modifiers ?? Qt.NoModifier);
        mouseMove(stage, from.x + 24, from.y, -1, Qt.LeftButton, modifiers ?? Qt.NoModifier);
        mouseMove(stage, to.x, to.y, -1, Qt.LeftButton, modifiers ?? Qt.NoModifier);
    }
    // A compositor can give no list of its workspaces, and the list can come or go later. The screen then
    // has the free space.
    function test_theOverviewTellsWorkspacesOnlyWithAList() {
        const map = createTemporaryObject(mapComponent, testCase);
        const workspaces = createTemporaryObject(workspacesComponent, testCase);
        const listed = workspaces.model;
        workspaces.model = [];
        workspaces.activeIndex = 0;
        const stage = makeStage(map, {
            workspaces: workspaces
        });
        const margin = Design.Metrics.pageMargin;
        compare(stage.previewRect.x, margin);

        workspaces.model = listed;
        workspaces.activeIndex = 2;
        compare(stage.previewRect.x, 2 * margin + 140);

        workspaces.model = [];
        compare(stage.previewRect.x, margin);
    }
    // The current workspace has the color of a selection and no edge. Keyboard focus is a ring outside it,
    // whole inside the list.
    function test_theCurrentWorkspaceKeepsItsLookWithFocus() {
        const map = createTemporaryObject(mapComponent, testCase);
        const stage = makeStage(map);
        const card = findChild(stage, "stage-workspace-0").button;
        verify(findChild(stage, "stage-workspace-0").current);
        verify(!findChild(stage, "stage-workspace-1").current);
        compare(card.width, 140);
        compare(card.height, 82);
        compare(card.background.radius, Design.Metrics.radiusCard);
        verify(Qt.colorEqual(card.background.color, Design.Theme.selected));
        // The pointer can be on the card since the test before.
        mouseMove(stage, stage.width - 1, stage.height - 1);
        tryVerify(() => Qt.colorEqual(findChild(stage, "stage-workspace-1").button.background.color, Design.Theme.card));
        compare(card.background.border.width, 0);
        const ring = findChild(card, "stage-workspace-ring");
        verify(ring !== null && !ring.visible);
        card.forceActiveFocus(Qt.TabFocusReason);
        verify(ring.visible);
        compare(card.background.border.width, 0);
        verify(FocusChecks.ringInside(ring, findChild(stage, "stage-workspaces")));
    }
    // The list has a name for each workspace. The stage shows only a name from the user, and tells a
    // screen reader the other one.
    function test_aWorkspaceShowsOnlyANameFromTheUser() {
        const map = createTemporaryObject(mapComponent, testCase);
        const workspaces = createTemporaryObject(namedWorkspacesComponent, testCase);
        const stage = makeStage(map, {
            workspaces: workspaces
        });
        const first = findChild(stage, "stage-workspace-0"), second = findChild(stage, "stage-workspace-1");
        const nameOf = card => findChild(card, "stage-workspace-name");
        verify(!nameOf(first).visible);
        compare(first.button.Accessible.name, "Desktop 1, 2 window(s)");
        verify(nameOf(second).visible);
        compare(nameOf(second).text, "Mail");
        // The card with the name is higher, and the column stays in the middle.
        verify(second.height > first.height);
        const top = first.mapToItem(stage, 0, 0).y, bottom = second.mapToItem(stage, 0, second.height).y;
        fuzzyCompare((top + bottom) / 2, stage.area.y + stage.area.height / 2, 1);
    }
    // A click on the current workspace changes nothing, so it does not show the pointer.
    function test_theWorkspaceCardsShowThePointer() {
        const map = createTemporaryObject(mapComponent, testCase);
        const stage = makeStage(map);
        for (const name of ["stage-workspace-0", "stage-workspace-1"]) {
            const workspace = findChild(stage, name), card = workspace.button;
            card.hoverEnabled = true;
            mouseMove(stage, stage.width - 1, stage.height - 1);
            const rest = workspace.current ? Design.Theme.selected : Design.Theme.card;
            tryVerify(() => Qt.colorEqual(card.background.color, rest));
            mouseMove(card, card.width / 2, card.height / 2);
            tryCompare(card, "hovered", true);
            tryVerify(() => Qt.colorEqual(card.background.color, workspace.current ? rest : Design.Theme.hover));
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
        compare(stage.Accessible.description, "Browser, Window");
        // A window with no title has the name of its app, and the text tells what the picture shows.
        map.windows = [
            {
                id: "c",
                windowId: "c",
                title: "",
                appId: "org.example.notes",
                minimized: true
            }
        ];
        compare(stage.Accessible.description, "Notes, minimized");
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
        map.mode = -1;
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
        map.mode = -1;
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
        map.mode = -1;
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
        // A click on a window of the screen does the same.
        stage.forceActiveFocus();
        keyClick(Qt.Key_Home);
        tryVerify(() => findChild(strip.itemAtIndex(0), "card-focus-ring").visible);
        map.mode = 0;
        map.cells = halves("window-1", "");
        const first = placeOf(stage, "window-1");
        tryVerify(() => findChild(strip.itemAtIndex(0), "card-focus-ring").visible);
        mouseClick(first, 8, first.height / 2);
        verify(!findChild(strip.itemAtIndex(0), "card-focus-ring").visible, "no ring after a click on a window of the screen");
    }
    // The window cards are one Tab stop. After an arrow key, Tab to another
    // control of the stage hides the cursor ring: only one ring shows. A
    // click on a card gives the card no focus, and the arrow keys still move
    // the cursor.
    function test_tabToAnotherControlLeavesOneRing() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = -1;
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
    // The room of the rings is outside the cards of the window list: the cards are 8 px below the screen, in
    // its middle, and 48 px high. The bar of the strip is one section below them.
    function test_theCardsOfTheWindowListKeepTheirPlaces() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = -1;
        map.windows = strip(["one"]);
        const stage = makeStage(map);
        const list = findChild(stage, "stage-window-list");
        tryVerify(() => list.itemAtIndex(0) !== null);
        const card = list.itemAtIndex(0).background;
        const p = card.mapToItem(stage, 0, 0);
        const screen = stage.previewRect;
        fuzzyCompare(p.x + card.width / 2, screen.x + screen.width / 2, 1);
        fuzzyCompare(p.y, screen.y + screen.height + 8, 0.5);
        compare(card.height, 48);
        const footer = findChild(stage, "stage-footer");
        fuzzyCompare(footer.y, p.y + 48 + Design.Metrics.gapSection, 0.5);
        verify(footer.y + footer.height <= stage.height - Design.Metrics.pageMargin);
    }
    // The clip of the window list reaches one ring room past the cards. Its scroll bar spans the cards and
    // ends 8 px below them.
    function test_theScrollBarKeepsItsPlace() {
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
        fuzzyCompare(s.x, strip.x + room, 0.5);
        fuzzyCompare(stripBar.width, strip.width - 2 * room, 0.5);
        fuzzyCompare(s.y + stripBar.height, stage.previewRect.y + stage.previewRect.height + 8 + 56, 0.5);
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
        // A portrait screen uses the width that it has.
        map.aspect = 0.625;
        const room = stage.width - 2 * Design.Metrics.pageMargin;
        verify(stage.previewRect.width === room || stage.previewRect.height > 1000);
        fuzzyCompare(stage.previewRect.width / stage.previewRect.height, 0.625, 0.01);
    }
    // The same in each mode.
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
        if (data.mode === 2)
            map.windows = strip(["a", "b"]);
        else
            map.cells = halves(data.mode === 0 ? "" : "a", "b");
        const stage = makeStage(map);
        const spy = createTemporaryObject(closeSpyComponent, testCase, {
            target: stage
        });
        if (data.mode === 0) {
            // The first click puts the selected window in the empty zone. The overview stays open.
            const zone = zoneOf(stage, 1);
            compare(zone.windowId, "");
            const at = centerOf(zone, stage);
            doubleTap(stage, at.x, at.y);
            compare(map.cells[0].windowId, "a");
            compare(map.activated, "");
            compare(spy.count, 0);
        }
        const right = placeOf(stage, "b");
        mouseClick(right, right.width / 2, right.height / 2);
        compare(stage.selectedId, "b");
        compare(map.activated, "", "one click only selects");
        wait(Application.styleHints.mouseDoubleClickInterval + 50);
        doubleTap(right, right.width / 2, right.height / 2);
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
        // The window b is in part on the screen, before its left edge.
        const windows = strip(["b", "a", "c"], -0.25);
        windows[0].stripT = 0.3;
        windows[0].focused = false;
        windows[1].stripT = 0.45;
        windows[1].focused = true;
        windows[2].stripT = 0.6;
        map.windows = windows;
        const workspaces = createTemporaryObject(workspacesComponent, testCase);
        const stage = makeStage(map, {
            workspaces: workspaces
        });
        const view = findChild(stage, "stage-strip");
        const window = placeOf(stage, "b");
        // The part in view is the one on the screen.
        tryVerify(() => Math.abs(view.contentX - view.width * 0.25) < 1);
        map.scrollDelta = 0;
        const at = Qt.point(window.width * 0.75, window.height / 2);
        const before = view.contentX;
        mouseClick(window, at.x, at.y);
        compare(stage.selectedId, "b");
        wait(50);
        compare(map.scrollDelta, 0, "the strip waits for the second click");
        compare(view.contentX, before);
        if (data.tag !== "one click") {
            if (data.tag === "open")
                stage.openSelected();
            else if (data.tag === "close")
                stage.open = false;
            else if (data.tag === "workspace")
                workspaces.activeIndex = 2;
            else if (data.tag === "second press")
                mousePress(window, at.x, at.y);
            else {
                stage.startWindowDrag(stage, "b", 10, 10, false);
                verify(stage.draggingWindow);
                if (data.tag === "quick drag")
                    stage.cancelWindowDrag();
            }
            wait(Application.styleHints.mouseDoubleClickInterval + 100);
            compare(map.scrollDelta, 0, "the strip stays");
            if (data.tag === "second press") {
                const screen = findChild(stage, "stage-screen");
                verify(screen.held);
                map.windows = windows.slice(1);
                tryCompare(screen, "held", false, 2000, "the window closed under the button");
                mouseRelease(stage, 1, 1);
            }
            return;
        }
        tryVerify(() => map.scrollDelta !== 0, 2000, "the strip shows the selected window");
        tryVerify(() => Math.abs(view.contentX) < 1, 3000, "the stage shows it too");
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
    function test_aDragMovesAWindowToAnotherWorkspace() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.cells = halves("a", "b");
        const stage = makeStage(map);
        const ws0 = findChild(stage, "stage-workspace-0"), ws1 = findChild(stage, "stage-workspace-1");
        const ghost = findChild(stage, "stage-drag-ghost");
        const window = placeOf(stage, "a");
        verify(!ghost.visible);
        const target = centerOf(ws1, stage);
        dragTo(stage, centerOf(window, stage), target);
        verify(stage.draggingWindow);
        verify(ghost.visible);
        compare(stage.dropDesktopIndex, 1);
        verify(ws1.dropTarget);
        verify(!ws0.dropTarget);
        // The target has the accent edge, and the window is small and dim.
        compare(ws1.button.background.border.width, Design.Metrics.focusWidth);
        verify(Qt.colorEqual(ws1.button.background.border.color, Design.Theme.accent));
        const frame = findChild(window, "stage-window-frame");
        tryCompare(frame, "opacity", 0.55);
        tryVerify(() => Math.abs(frame.scale - 0.86) < 0.01);

        mouseRelease(stage, target.x, target.y, Qt.LeftButton);
        compare(map.movedToDesktopCalls, [
            {
                id: "a",
                index: 1
            }
        ]);
        verify(!stage.draggingWindow);
        verify(!ghost.visible);
        compare(ws1.button.background.border.width, 0);
        tryCompare(frame, "opacity", 1);
    }
    function test_dragScrollingCardOntoAnotherDesktopCallsMoveToDesktop() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = -1;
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

        const list = findChild(stage, "stage-window-list");
        const card = list.itemAtIndex(0);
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
    function test_aDropOnTheCurrentWorkspaceAndEscapeMoveNothing() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.cells = halves("a", "b");
        const stage = makeStage(map);
        const ws0 = findChild(stage, "stage-workspace-0"), ws1 = findChild(stage, "stage-workspace-1");
        const start = centerOf(placeOf(stage, "a"), stage), same = centerOf(ws0, stage), other = centerOf(ws1, stage);
        dragTo(stage, start, same);
        verify(stage.draggingWindow);
        compare(stage.dropDesktopIndex, -1);
        verify(!ws0.dropTarget);
        mouseRelease(stage, same.x, same.y, Qt.LeftButton);
        verify(!stage.draggingWindow);
        compare(map.movedToDesktopCalls.length, 0);

        // Escape ends the drag, and the stage stays open.
        let closedCount = 0;
        stage.closeRequested.connect(() => closedCount += 1);
        dragTo(stage, start, other);
        verify(ws1.dropTarget);
        // The other keys wait until the drag ends.
        const selected = stage.selectedId;
        keyClick(Qt.Key_Right);
        compare(stage.selectedId, selected);
        keyClick(Qt.Key_Return);
        compare(map.activated, "");
        keyClick(Qt.Key_Escape);
        verify(!stage.draggingWindow);
        verify(!ws1.dropTarget);
        compare(closedCount, 0);
        // The button is still down.
        mouseMove(stage, other.x + 4, other.y);
        verify(!stage.draggingWindow);
        mouseRelease(stage, other.x + 4, other.y, Qt.LeftButton);
        compare(map.movedToDesktopCalls.length, 0);
        compare(map.movedCalls.length, 0);
    }
    // A window that closes, a zone that becomes empty, and a stage that closes end the drag.
    function test_aDragEndsWhenItsWindowGoes_data() {
        return [
            {
                tag: "the stage closes",
                end: (stage, map) => stage.open = false
            },
            {
                tag: "the window closes",
                end: (stage, map) => {
                    map.windows = map.windows.filter(window => window.windowId !== "a");
                    map.cells = halves("", "b");
                }
            },
            {
                tag: "the workspace changes",
                end: (stage, map) => stage.workspaces.activeIndex = 2
            }
        ];
    }
    function test_aDragEndsWhenItsWindowGoes(data) {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 0;
        map.cells = halves("a", "b");
        const stage = makeStage(map);
        const ws1 = findChild(stage, "stage-workspace-1");
        const target = centerOf(ws1, stage);
        dragTo(stage, centerOf(placeOf(stage, "a"), stage), target);
        verify(ws1.dropTarget);
        data.end(stage, map);
        verify(!stage.draggingWindow);
        verify(!findChild(stage, "stage-workspace-1").dropTarget);
        mouseRelease(stage, target.x, target.y, Qt.LeftButton);
        wait(20);
        compare(map.movedToDesktopCalls.length, 0);
        compare(map.movedCalls.length, 0);
    }
    // In the snapping mode, a drag shows the numbers of the zones, and the zone below the pointer takes
    // the window. A window in no zone comes from its card.
    function test_aDragShowsTheZones() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 0;
        map.cells = halves("a", "");
        const stage = makeStage(map);
        const first = placeOf(stage, "a"), second = zoneOf(stage, 2);
        const zone = place => findChild(place, "stage-zone");
        verify(!zone(first).visible, "a zone with a window shows only its window");
        const icon = findChild(first, "stage-window-icon");
        verify(icon.visible);
        verify(zone(second).visible);
        verify(!zone(second).active);
        const target = centerOf(second, stage);
        dragTo(stage, centerOf(first, stage), target);
        verify(zone(first).visible);
        compare(zone(first).label, "1");
        verify(!icon.visible, "the number has the place of the icon");
        verify(!zone(first).active);
        verify(zone(second).active);
        mouseRelease(stage, target.x, target.y, Qt.LeftButton);
        compare(map.movedCalls, [
            {
                from: "zone-1",
                to: "zone-2"
            }
        ]);
        verify(!zone(first).visible);

        // The window b is in no zone.
        const list = findChild(stage, "stage-window-list");
        const card = list.itemAtIndex(0);
        compare(card.windowId, "b");
        dragTo(stage, centerOf(card, stage), target);
        verify(zone(second).active);
        mouseRelease(stage, target.x, target.y, Qt.LeftButton);
        compare(map.cells[1].windowId, "b");
    }
    function test_horizontalDragOnOverflowingWindowListReachesFilmstrip() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = -1;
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
    // A drag in a strip moves a column. With Shift, which the user can also press or release during the drag,
    // the window becomes a tab.
    function test_aDragInAStripMovesAColumnOrAddsATab() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.windows = strip(["a", "b"]);
        const stage = makeStage(map);
        const second = placeOf(stage, "b");
        const start = centerOf(placeOf(stage, "a"), stage), end = centerOf(second, stage);
        const mark = findChild(second, "stage-tab-target"), zone = findChild(second, "stage-zone"), pill = findChild(stage, "stage-tab-pill");
        const drop = modifiers => mouseRelease(stage, end.x, end.y, Qt.LeftButton, modifiers);
        const moved = {
            from: "a",
            to: "b"
        };

        dragTo(stage, start, end);
        verify(zone.visible && zone.active);
        // The two edges are one: the target has the corners of the window.
        const frame = findChild(second, "stage-window-frame");
        compare(zone.radius, frame.radius);
        verify(!mark.visible && !pill.visible);
        drop(Qt.NoModifier);
        compare(map.movedCalls, [moved]);
        compare(map.tabbedCalls.length, 0);

        dragTo(stage, start, end, Qt.ShiftModifier);
        verify(mark.visible && pill.visible);
        verify(!zone.visible);
        compare(mark.bottomLeftRadius, frame.radius);
        verify(frame.titleHeight > 0);
        compare(mark.mapToItem(frame, 0, 0).y, frame.titleHeight + frame.border.width);
        compare(mark.mapToItem(frame, 0, mark.height).y, frame.height);
        compare(mark.width, frame.width);
        compare(findChild(stage, "stage-tab-text").text, "Add Window a as tab");
        drop(Qt.ShiftModifier);
        compare(map.tabbedCalls, [moved]);
        compare(map.movedCalls.length, 1);

        dragTo(stage, start, end);
        verify(!mark.visible);
        keyPress(Qt.Key_Shift);
        verify(mark.visible);
        drop(Qt.ShiftModifier);
        keyRelease(Qt.Key_Shift);
        compare(map.tabbedCalls.length, 2);

        dragTo(stage, start, end, Qt.ShiftModifier);
        verify(mark.visible);
        keyRelease(Qt.Key_Shift);
        verify(!mark.visible);
        drop(Qt.NoModifier);
        compare(map.movedCalls.length, 2);
        compare(map.tabbedCalls.length, 2);
    }
    // A card also takes the Shift key, when it is down before the drag.
    function test_aCardAddsATab() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.windows = strip(["a", "b"]).map(window => Object.assign(window, {
                floating: window.id === "a"
            }));
        const stage = makeStage(map);
        const card = findChild(stage, "stage-window-list").itemAtIndex(0);
        const end = centerOf(placeOf(stage, "b"), stage);
        dragTo(stage, centerOf(card, stage), end, Qt.ShiftModifier);
        mouseRelease(stage, end.x, end.y, Qt.LeftButton, Qt.ShiftModifier);
        compare(map.tabbedCalls, [
            {
                from: "a",
                to: "b"
            }
        ]);
    }
    // The selected window has the accent edge, and the keyboard adds its ring, in each mode.
    function test_theSelectedWindowShows_data() {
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
    function test_theSelectedWindowShows(data) {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = data.mode;
        if (data.mode === 2)
            map.windows = strip(["a", "b"]);
        else
            map.cells = halves("a", "b");
        const stage = makeStage(map);
        const frame = id => findChild(placeOf(stage, id), "stage-window-frame");
        const ring = id => findChild(placeOf(stage, id), "stage-window-cursor");
        compare(stage.selectedId, "a");
        verify(frame("a").focused && !frame("b").focused);
        verify(!ring("a").visible && !ring("b").visible);
        keyClick(Qt.Key_Right);
        verify(!frame("a").focused && frame("b").focused);
        verify(!ring("a").visible && ring("b").visible);
        verify(FocusChecks.ringInside(ring("b"), findChild(stage, "stage-screen")));
        compare(frame("b").border.width, Design.Metrics.focusWidth);
        // No button that does nothing.
        verify(!frame("a").buttons);
    }
    // Each window that the user can select shows: on the screen, or as a card below it.
    function test_eachWindowShows_data() {
        return [
            {
                tag: "in no zone",
                mode: 0,
                cards: ["b"]
            },
            {
                tag: "placement off",
                mode: -1,
                cards: ["a", "b"]
            },
            {
                tag: "tiling",
                mode: 1,
                cards: []
            },
            {
                // The strip can show the window b, which is not on the screen now.
                tag: "scrolling",
                mode: 2,
                more: {
                    x: 1.5,
                    offscreen: true
                },
                cards: []
            },
            {
                tag: "behind a tab",
                mode: 2,
                more: {
                    x: 0,
                    columnIndex: 0,
                    hidden: true
                },
                cards: []
            },
            {
                tag: "floating beside a strip",
                mode: 2,
                more: {
                    floating: true
                },
                cards: ["b"]
            },
            {
                tag: "minimized beside a strip",
                mode: 2,
                more: {
                    minimized: true
                },
                cards: ["b"]
            }
        ];
    }
    function test_eachWindowShows(data) {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = data.mode;
        if (data.mode === 2)
            map.windows = strip(["a", "b"]).map(window => window.id === "b" ? Object.assign(window, data.more) : window);
        else
            map.cells = data.mode < 0 ? [] : halves("a", data.mode === 0 ? "" : "b");
        const stage = makeStage(map);
        const list = findChild(stage, "stage-window-list");
        compare(list.visible, data.cards.length > 0);
        compare(stage.cardWindows.map(window => window.windowId), data.cards);
        compare(placesOf(stage).filter(place => place.windowId !== "").length, data.more?.hidden ? 1 : 2 - data.cards.length);
        keyClick(Qt.Key_Right);
        compare(stage.selectedId, "b");
        if (data.cards.length > 0)
            tryVerify(() => list.itemAtIndex(data.cards.indexOf("b"))?.cursor === true);
        const card = data.cards.length > 0 ? list.itemAtIndex(data.cards.indexOf("b")) : null;
        if (card) {
            compare(card.Accessible.name, map.windows[1].title);
            compare(card.Accessible.description, ["Window", data.more?.minimized ? "minimized" : data.more?.floating ? "floating" : ""].filter(part => part !== "").join(", "));
        }
    }
    // The menu of a window moves it with no drag. The keyboard, the mouse and a finger open it, on a window of
    // the screen and on a card.
    function test_theMenuMovesAWindow_data() {
        return [
            {
                tag: "keyboard",
                by: "key"
            },
            {
                tag: "mouse",
                by: "mouse"
            },
            {
                tag: "mouse on a card",
                by: "mouse",
                card: true
            },
            {
                tag: "finger",
                by: "touch"
            },
            {
                tag: "finger on a card",
                by: "touch",
                card: true
            }
        ];
    }
    function test_theMenuMovesAWindow(data) {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 0;
        map.cells = halves("a", data.card ? "" : "b");
        const stage = makeStage(map);
        const menu = findChild(stage, "stage-menu");
        const openMenu = () => {
            if (data.by === "key") {
                keyClick(Qt.Key_End);
                keyClick(Qt.Key_Menu);
            } else {
                const item = data.card ? findChild(stage, "stage-window-list").itemAtIndex(0) : placeOf(stage, "b");
                const at = centerOf(item, stage);
                if (data.by === "mouse") {
                    mouseClick(stage, at.x, at.y, Qt.RightButton);
                } else {
                    const finger = touchEvent(stage);
                    finger.press(1, stage, at.x, at.y).commit();
                    tryVerify(() => menu.shown, 3000);
                    finger.release(1, stage, at.x, at.y).commit();
                }
            }
            tryVerify(() => menu.shown);
            compare(menu.windowId, "b");
            compare(stage.selectedId, "b");
            verify(menu.activeFocus);
        };
        openMenu();
        compare(menu.items.map(item => item.id ?? "title"), ["title", "open", "workspaces", "zones"]);
        // Escape closes the menu, and the stage stays with the focus.
        keyClick(Qt.Key_Escape);
        verify(!menu.shown && stage.open && stage.activeFocus);
        compare(stage._cursorShown, data.by === "key");

        openMenu();
        for (const key of [Qt.Key_Down, Qt.Key_Down, Qt.Key_Right, Qt.Key_Return])
            keyClick(key);
        compare(map.movedToDesktopCalls, [
            {
                "id": "b",
                "index": 1
            }
        ]);
        verify(!menu.shown && stage.activeFocus);

        openMenu();
        for (const key of [Qt.Key_Down, Qt.Key_Return])
            keyClick(key);
        compare(map.activated, "b");

        openMenu();
        for (const key of [Qt.Key_End, Qt.Key_Right, Qt.Key_Return])
            keyClick(key);
        compare(map.cells[0].windowId, "b");
    }
    function longTouch(stage, at) {
        const finger = touchEvent(stage);
        finger.press(1, stage, at.x, at.y).commit();
        tryVerify(() => findChild(stage, "stage-menu").shown, 3000);
        finger.release(1, stage, at.x, at.y).commit();
    }
    // A long press takes only its own click. The next press of the mouse selects the window.
    function test_aClickAfterALongPressSelects_data() {
        return [
            {
                tag: "window",
                card: false
            },
            {
                tag: "card",
                card: true
            }
        ];
    }
    function test_aClickAfterALongPressSelects(data) {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 0;
        map.cells = halves("a", data.card ? "" : "b");
        const stage = makeStage(map);
        const at = centerOf(data.card ? findChild(stage, "stage-window-list").itemAtIndex(0) : placeOf(stage, "b"), stage);
        // The finger goes up outside of the window, so no click comes.
        const finger = touchEvent(stage);
        finger.press(1, stage, at.x, at.y).commit();
        tryVerify(() => findChild(stage, "stage-menu").shown, 3000);
        finger.move(1, stage, at.x, 2).commit();
        finger.release(1, stage, at.x, 2).commit();
        keyClick(Qt.Key_Escape);
        stage.select(0);
        compare(stage.selectedId, "a");
        mouseClick(stage, at.x, at.y);
        compare(stage.selectedId, "b");
        verify(stage.open);
    }
    // A press on an entry that moves to another entry does not drag the window behind the menu.
    function test_aDragOnTheMenuMovesNoWindow_data() {
        return test_aClickAfterALongPressSelects_data();
    }
    function test_aDragOnTheMenuMovesNoWindow(data) {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 0;
        map.cells = halves("a", data.card ? "" : "b");
        const stage = makeStage(map);
        const menu = findChild(stage, "stage-menu");
        const source = data.card ? findChild(stage, "stage-window-list").itemAtIndex(0) : placeOf(stage, "a");
        const at = centerOf(source, stage);
        // The menu opens down, so the one at the lower edge of the screen covers the card.
        if (data.card)
            mouseClick(stage, at.x - 20, placeOf(stage, "a").mapToItem(stage, 0, placeOf(stage, "a").height).y - 6, Qt.RightButton);
        else
            mouseClick(stage, at.x, at.y, Qt.RightButton);
        tryVerify(() => menu.shown);
        // The part of the menu that is above the window.
        const onSource = point => source.contains(source.mapFromItem(stage, point.x, point.y));
        const row = FocusChecks.itemsUnder(menu, node => node.objectName === "menuItem" && node.visible).find(item => onSource(centerOf(item, stage)));
        verify(row, "an entry is above the window");
        const from = centerOf(row, stage);
        mousePress(stage, from.x, from.y);
        for (const by of [6, 14, 24])
            mouseMove(stage, from.x + by, from.y, -1, Qt.LeftButton);
        verify(!stage.draggingWindow);
        verify(menu.shown);
        mouseRelease(stage, from.x + 24, from.y);
        compare(map.movedCalls, []);
    }
    // A press beside the menu only closes it, also when the pointer then moves.
    function test_aPressBesideTheMenuMovesNoWindow_data() {
        return test_aClickAfterALongPressSelects_data();
    }
    function test_aPressBesideTheMenuMovesNoWindow(data) {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 0;
        map.cells = halves("a", data.card ? "" : "b");
        const stage = makeStage(map);
        const menu = findChild(stage, "stage-menu");
        const a = centerOf(placeOf(stage, "a"), stage);
        const b = centerOf(data.card ? findChild(stage, "stage-window-list").itemAtIndex(0) : placeOf(stage, "b"), stage);
        mouseClick(stage, a.x - 100, a.y - 100, Qt.RightButton);
        tryVerify(() => menu.shown);
        mousePress(stage, b.x, b.y);
        verify(!menu.shown);
        for (const part of [0.1, 0.3, 0.6, 1]) {
            mouseMove(stage, b.x + (a.x - b.x) * part, b.y + (a.y - b.y) * part, 20, Qt.LeftButton);
            verify(!stage.draggingWindow);
        }
        mouseRelease(stage, a.x, a.y);
        compare(map.movedCalls, []);
        compare(map.cells[0].windowId, "a");
        // The next press can move a window.
        dragTo(stage, b, a);
        verify(stage.draggingWindow);
        keyClick(Qt.Key_Escape);
        mouseRelease(stage, a.x, a.y);
    }
    function test_aFingerBesideTheMenuMovesNoWindow() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 0;
        map.cells = halves("a", "b");
        const stage = makeStage(map);
        const menu = findChild(stage, "stage-menu");
        const a = centerOf(placeOf(stage, "a"), stage);
        const b = centerOf(placeOf(stage, "b"), stage);
        mouseClick(stage, a.x - 100, a.y - 100, Qt.RightButton);
        tryVerify(() => menu.shown);
        const finger = touchEvent(stage);
        finger.press(1, stage, b.x, b.y).commit();
        verify(!menu.shown);
        for (const part of [0.1, 0.3, 0.6, 1]) {
            wait(20);
            finger.move(1, stage, b.x + (a.x - b.x) * part, b.y).commit();
            verify(!stage.draggingWindow);
        }
        finger.release(1, stage, a.x, b.y).commit();
        compare(map.movedCalls, []);
        verify(!menu.shown);
    }
    // A short tap of a finger selects, and it does not open the menu for a moment.
    function test_aShortTapOpensNoMenu() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 0;
        map.cells = halves("a", "");
        const stage = makeStage(map);
        let changes = 0;
        findChild(stage, "stage-menu").shownChanged.connect(() => ++changes);
        for (const [item, id] of [[findChild(stage, "stage-window-list").itemAtIndex(0), "b"], [placeOf(stage, "a"), "a"]]) {
            const at = centerOf(item, stage);
            const finger = touchEvent(stage);
            finger.press(1, stage, at.x, at.y).commit();
            finger.release(1, stage, at.x, at.y).commit();
            compare(stage.selectedId, id);
        }
        compare(changes, 0);
    }
    // The strip does not move below its menu, with the finger that opened it or with the wheel.
    function test_theStripStaysBelowTheMenu() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.windows = strip(["a", "b", "c", "d", "e"]);
        const stage = makeStage(map);
        const menu = findChild(stage, "stage-menu");
        const view = findChild(stage, "stage-strip");
        const at = centerOf(placeOf(stage, "b"), stage);
        const finger = touchEvent(stage);
        finger.press(1, stage, at.x, at.y).commit();
        tryVerify(() => menu.shown, 3000);
        for (const by of [20, 60, 140, 300])
            finger.move(1, stage, at.x - by, at.y).commit();
        finger.release(1, stage, at.x - 300, at.y).commit();
        verify(menu.shown);
        mouseWheel(stage, view.mapToItem(stage, 20, 20).x, view.mapToItem(stage, 20, 20).y, 0, -240);
        wait(50);
        compare(view.contentX, 0);
        keyClick(Qt.Key_Escape);
        tryVerify(() => view.interactive);
        mouseWheel(stage, view.mapToItem(stage, 20, 20).x, view.mapToItem(stage, 20, 20).y, 0, -240);
        tryVerify(() => view.contentX > 0);
    }
    // Another window takes the focus while the menu is open. The keys work again when the focus comes back.
    function test_theKeysWorkAfterAnotherWindow() {
        const map = createTemporaryObject(mapComponent, testCase);
        const stage = makeStage(map);
        const spy = createTemporaryObject(closeSpyComponent, testCase, {
            target: stage
        });
        keyClick(Qt.Key_Menu);
        verify(findChild(stage, "stage-menu").activeFocus);
        const other = createTemporaryObject(windowComponent, testCase);
        other.requestActivate();
        tryVerify(() => other.active);
        stage.Window.window.requestActivate();
        tryVerify(() => stage.Window.window.active);
        tryVerify(() => stage.activeFocus);
        keyClick(Qt.Key_Escape);
        compare(spy.count, 1);
    }
    // An entry has the position of a workspace or the name of a zone. The menu goes when they change.
    function test_theMenuGoesWithItsPlaces() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 0;
        map.cells = halves("a", "b");
        const stage = makeStage(map);
        const menu = findChild(stage, "stage-menu");
        keyClick(Qt.Key_Menu);
        verify(menu.shown);
        // The same workspaces and zones keep it.
        stage.workspaces.model = stage.workspaces.model.slice();
        map.cells = halves("a", "b");
        wait(50);
        verify(menu.shown);
        stage.workspaces.model = stage.workspaces.model.concat([
            {
                name: "Mail",
                workspaceId: "mail",
                isActive: false,
                canRemove: false
            }
        ]);
        tryVerify(() => !menu.shown);
        verify(stage.activeFocus);
        keyClick(Qt.Key_Menu);
        verify(menu.shown);
        map.cells = halves("a", "b").slice(0, 1);
        tryVerify(() => !menu.shown);
    }
    // The menu has only what the map can do, and it goes with its window.
    function test_theMenuFitsItsWindow() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.cells = halves("a", "b");
        const stage = makeStage(map, {
            workspaces: null
        });
        const menu = findChild(stage, "stage-menu");
        keyClick(Qt.Key_F10, Qt.ShiftModifier);
        verify(menu.shown);
        compare(menu.items.map(item => item.id ?? "title"), ["title", "open"]);
        compare(menu.boundsMargin, Design.Metrics.space8);
        map.windows = map.windows.slice(1);
        verify(!menu.shown);
        verify(stage.activeFocus);
        keyClick(Qt.Key_Menu);
        verify(menu.shown);
        map.windows = [];
        verify(!menu.shown);
        keyClick(Qt.Key_Menu);
        verify(!menu.shown);
    }
    // A minimized window has no place in a zone, so a click on the zone does not put it there.
    function test_anEmptyZoneTakesTheSelectedWindow() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 0;
        map.windows = [
            {
                id: "a",
                windowId: "a",
                title: "Editor",
                minimized: true
            }
        ];
        map.cells = halves("", "");
        const stage = makeStage(map);
        const zone = zoneOf(stage, 2);
        mouseClick(zone);
        compare(map.cells[1].windowId, "");
        map.windows = [
            {
                id: "a",
                windowId: "a",
                title: "Editor"
            }
        ];
        mouseClick(zoneOf(stage, 2));
        compare(map.cells[1].windowId, "a");
    }
    // The choice takes a tap for itself. The ground below it does not close the stage.
    function test_aTapOnTheChoiceKeepsTheStage() {
        const map = createTemporaryObject(mapComponent, testCase);
        const stage = makeStage(map);
        const spy = createTemporaryObject(closeSpyComponent, testCase, {
            target: stage
        });
        const choice = findChild(stage, "stage-placement");
        const at = choice.mapToItem(stage, choice.width - 20, choice.height / 2);
        const finger = touchEvent(stage);
        finger.press(1, stage, at.x, at.y).commit();
        finger.release(1, stage, at.x, at.y).commit();
        compare(map.modeCalls, [2]);
        const edge = choice.mapToItem(stage, choice.width / 2, 1);
        mouseClick(stage, edge.x, edge.y);
        compare(spy.count, 0);
    }
    // A window can change its title in a drag of its card, and the list keeps its position.
    function test_aNewTitleKeepsTheDragOfACard() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = -1;
        const ids = Array.from({
            length: 14
        }, (unused, at) => "w" + at);
        map.windows = strip(ids);
        const stage = makeStage(map);
        const list = findChild(stage, "stage-window-list");
        list.contentX = 200;
        const card = list.itemAtIndex(3);
        dragTo(stage, centerOf(card, stage), centerOf(findChild(stage, "stage-workspace-1"), stage));
        compare(stage.dragWindowId, "w3");
        map.windows = map.windows.map(window => Object.assign({}, window, {
                title: "New " + window.id
            }));
        wait(20);
        compare(stage.dragWindowId, "w3");
        compare(list.contentX, 200);
        compare(list.itemAtIndex(3).windowInfo.title, "New w3");
        const to = centerOf(findChild(stage, "stage-workspace-1"), stage);
        mouseRelease(stage, to.x, to.y);
        compare(map.movedToDesktopCalls.length, 1);
    }
    // The list of the workspaces can scroll below a pointer that does not move.
    function test_theDropFollowsTheScrolledWorkspaces() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.cells = halves("a", "b");
        const workspaces = createTemporaryObject(workspacesComponent, testCase);
        workspaces.model = Array.from({
            length: 20
        }, (unused, at) => ({
                    name: "W" + at,
                    workspaceId: "w" + at,
                    isActive: at === 19,
                    canRemove: false
                }));
        workspaces.activeIndex = 20;
        const stage = makeStage(map, {
            workspaces: workspaces
        });
        const list = findChild(stage, "stage-workspaces");
        // The current workspace shows.
        tryVerify(() => list.contentY > 0 && Math.abs(list.contentY - (list.contentHeight - list.height)) < 2);
        list.contentY = 0;
        const to = centerOf(findChild(stage, "stage-workspace-1"), stage);
        dragTo(stage, centerOf(placeOf(stage, "a"), stage), to);
        compare(stage.dropDesktopIndex, 1);
        const step = findChild(stage, "stage-workspace-3").y - findChild(stage, "stage-workspace-1").y;
        list.contentY = step;
        compare(stage.dropDesktopIndex, 3);
        mouseRelease(stage, to.x, to.y);
        compare(map.movedToDesktopCalls[0].index, 3);
        // A switch with a shortcut also shows its workspace.
        workspaces.activeIndex = 1;
        tryVerify(() => list.contentY < 1);
    }
    // The placement service refuses a mode that stays off, and the choice tells why.
    function test_theStageTellsWhyAModeIsRefused() {
        const map = createTemporaryObject(refusingMapComponent, testCase);
        const stage = createTemporaryObject(stageComponent, testCase, {
            open: true,
            mapFor: () => map
        });
        const message = findChild(stage, "stage-refusal");
        compare(map.modeFault, "", "a refusal from before the stage opened");
        verify(!message.visible);
        map.refusedMode = 1;
        map.modeFault = "screen_off";
        verify(message.visible);
        compare(message.text, "Tiling is off for this screen");
        const choice = findChild(stage, "stage-placement");
        waitForRendering(stage);
        verify(message.mapToItem(stage, 0, message.height).y <= choice.mapToItem(stage, 0, 0).y);
        verify(choice.mapToItem(stage, 0, choice.height).y <= stage.height);
        map.modeFault = "";
        verify(!message.visible);
    }
    // With placement off, no mode is on. The service can refuse a mode, and the choice then stays.
    function test_theChoiceShowsTheModeOfTheMap() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = -1;
        const stage = makeStage(map);
        const choice = findChild(stage, "stage-placement");
        compare(choice.value, -1);
        compare(choice.Accessible.description, "Placement off");
        mouseClick(choice, choice.width - 20, choice.height / 2);
        compare(map.modeCalls, [2]);
        compare(choice.value, -1);
        map.mode = 1;
        compare(choice.value, 1);
        compare(choice.Accessible.description, "Tiling");
    }
    // A change to a strip that shows other windows keeps the selected window in view.
    function test_aNewStripShowsTheSelectedWindow() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.cells = halves("a", "b");
        const stage = makeStage(map);
        compare(stage.selectedId, "a");
        map.mode = 2;
        map.windows = strip(["a", "b", "c", "d"], -1);
        const view = findChild(stage, "stage-strip");
        tryCompare(view, "contentX", 0);
        verify(placeOf(stage, "a").isInView);
        // The part of the screen shows when it has the selected window.
        map.windows = strip(["a", "b", "c", "d"], 0);
        map.windows = strip(["c", "d", "a", "b"], -1);
        tryCompare(view, "contentX", view.width);
    }
    // Only a zone has a number, so the target of a drag in the tiling mode keeps its icon.
    function test_aTilingTargetKeepsItsIcon() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 1;
        map.cells = halves("a", "b");
        const stage = makeStage(map);
        const second = placeOf(stage, "b"), icon = findChild(second, "stage-window-icon");
        verify(icon.visible);
        dragTo(stage, centerOf(placeOf(stage, "a"), stage), centerOf(second, stage));
        const zone = findChild(second, "stage-zone");
        verify(zone.active);
        compare(zone.label, "");
        verify(icon.visible);
        stage.cancelWindowDrag();
        mouseRelease(stage, 1, 1, Qt.LeftButton);
    }
    function test_aFullWidthWindowFillsTheView() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.windows = strip(["a", "b", "c"], 0).map((window, at) => Object.assign(window, {
                x: at,
                w: 1,
                focused: at === 0
            }));
        const stage = makeStage(map);
        const view = findChild(stage, "stage-strip");
        findChild(stage, "stage-screen").animated = false;
        stage.select(1);
        tryVerify(() => Math.abs(view.contentX - view.width) < 1, 3000);
    }
    // A window that comes into view keeps the space to the edge that a window at the end of the strip has.
    function test_aWindowComesIntoViewWithItsSpace() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.windows = strip(["a", "b", "c", "d", "e"], 0).map((window, at) => Object.assign(window, {
                x: at * 0.4,
                w: 0.4,
                focused: at === 0
            }));
        const stage = makeStage(map);
        const view = findChild(stage, "stage-strip"), space = Design.Metrics.space8 / 2;
        tryCompare(view, "contentX", 0);
        // The spring goes past its end, so a test of a moving strip can pass by chance.
        findChild(stage, "stage-screen").animated = false;
        const viewAt = at => {
            // The strip gets the selected window into view after this event.
            wait(50);
            tryVerify(() => Math.abs(view.contentX - at) < 1, 3000);
        };
        const frame = findChild(placeOf(stage, "e"), "stage-window-frame");
        verify(!frame.visible, "a window outside of the view does not draw");
        stage.select(2);
        viewAt(view.width * 0.2 + space);
        // This window is in view, so the strip stays.
        stage.select(1);
        viewAt(view.width * 0.2 + space);
        stage.select(4);
        viewAt(view.width);
        tryVerify(() => frame.visible);
        stage.select(1);
        viewAt(view.width * 0.4 - space);
        stage.select(0);
        viewAt(0);
    }
    // The strip moves in the stage, and its bar shows the part in view.
    function test_theStripMovesInTheStage() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.windows = strip(["a", "b", "c", "d"], -0.5).map(window => Object.assign(window, {
                focused: window.id === "b"
            }));
        const stage = makeStage(map);
        const view = findChild(stage, "stage-strip"), bar = findChild(stage, "stage-strip-bar"), part = findChild(stage, "stage-strip-view");
        compare(view.contentWidth, view.width * 2);
        tryCompare(bar, "opacity", 1);
        tryVerify(() => Math.abs(view.contentX - view.width / 2) < 1, 3000, "it starts at the part on the screen");
        fuzzyCompare(part.x, bar.width / 4, 1);
        fuzzyCompare(part.width, bar.width / 2, 1);
        keyClick(Qt.Key_End);
        tryVerify(() => Math.abs(view.contentX - view.width) < 1, 3000);
        fuzzyCompare(part.x, bar.width / 2, 1);
        mouseWheel(view, view.width / 2, view.height / 2, 0, 120);
        tryVerify(() => Math.abs(view.contentX - view.width * 0.8) < 1, 3000);
        // A strip that fits has no bar.
        map.windows = strip(["a", "b"]);
        tryCompare(bar, "opacity", 0);
    }
    // A column of tabs shows its tabs, and a press on one selects it.
    function test_aTabGroupShowsItsTabs() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        const windows = strip(["a", "b", "c"]);
        windows[1].columnIndex = 0;
        windows[1].x = 0;
        windows[1].hidden = true;
        map.windows = windows;
        const stage = makeStage(map);
        const group = placeOf(stage, "a");
        const tabs = () => FocusChecks.itemsUnder(findChild(stage, "stage-screen"), node => node.objectName === "stage-window-tab" && node.visible);
        verify(findChild(group, "stage-window-tabs").visible);
        verify(!findChild(placeOf(stage, "c"), "stage-window-tabs").visible);
        compare(tabs().map(tab => tab.text), ["Window a", "Window b"]);
        compare(tabs().map(tab => tab.tone), ["accent", "neutral"]);
        // A drag of a tab moves its window, not the one that shows.
        const to = centerOf(findChild(stage, "stage-workspace-1"), stage);
        dragTo(stage, centerOf(tabs()[1], stage), to);
        compare(stage.dragWindowId, "b");
        mouseRelease(stage, to.x, to.y);
        compare(map.movedToDesktopCalls.map(call => call.id), ["b"]);
        // A long title does not push the next tab out of the bar.
        map.windows = map.windows.map(window => window.id === "a" ? Object.assign({}, window, {
                title: "A long title of a page ".repeat(8)
            }) : window);
        // The row gives the tabs their places in the next frame.
        wait(50);
        verify(tabs()[1].mapToItem(placeOf(stage, "a"), tabs()[1].width, 0).x <= placeOf(stage, "a").width);
        mouseClick(tabs()[1]);
        compare(stage.selectedId, "b");
        verify(placeOf(stage, "b") !== null);
        compare(placeOf(stage, "a"), null);
        tryVerify(() => tabs().map(tab => tab.tone).join() === "neutral,accent");
        // A press on a tab goes on when a tab gets a new title.
        const first = centerOf(tabs()[0], stage);
        mousePress(stage, first.x, first.y);
        map.windows = map.windows.map(window => window.id === "b" ? Object.assign({}, window, {
                title: "New title"
            }) : window);
        wait(20);
        mouseRelease(stage, first.x, first.y);
        compare(stage.selectedId, "a");
    }
    // A window that wants attention has a dot. When its dot is not in view, the bar of the strip has one.
    function test_theBarTellsAWindowThatWantsAttention() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        const asking = ids => strip(["a", "b", "c", "d"]).map(window => Object.assign(window, {
                    urgent: ids.includes(window.id)
                }));
        map.windows = asking(["d"]);
        const stage = makeStage(map);
        const view = findChild(stage, "stage-strip"), bar = findChild(stage, "stage-strip-bar"), part = findChild(stage, "stage-strip-view");
        const marks = () => FocusChecks.itemsUnder(bar, node => node.objectName === "stage-strip-urgent" && node.visible);
        tryVerify(() => marks().length === 1);
        const last = marks()[0];
        verify(last.x > part.x + part.width, "it is at the place of the window");
        verify(last.x + last.width <= bar.width + 2 * Design.Metrics.space2);
        verify(last.height > bar.height, "it is a mark of its own");
        compare(last.Accessible.name, "Window d needs attention");
        compare(placeOf(stage, "d").Accessible.description, "Window, needs attention");
        // The window comes into view, and its own dot shows.
        keyClick(Qt.Key_End);
        tryVerify(() => Math.abs(view.contentX - view.width) < 1, 3000);
        compare(marks().length, 0);
        verify(findChild(placeOf(stage, "d"), "stage-window-urgent").visible);
        // The window can also be before the part in view, and each window has its dot at its own place.
        map.windows = asking(["a", "b", "d"]);
        tryVerify(() => marks().length === 2);
        marks().forEach((mark, at) => {
            fuzzyCompare(mark.x + mark.width / 2, bar.width * (at + 1) / 4, 8);
            verify(mark.x + mark.width / 2 < part.x);
        });
        map.windows = asking([]);
        tryVerify(() => marks().length === 0);
    }
    // The start of a strip can be before the screen, and a strip can go down.
    function test_theBarHasThePlaceOfAWindowInEachStrip_data() {
        return [
            {
                tag: "horizontal",
                vertical: false
            },
            {
                tag: "vertical",
                vertical: true
            }
        ];
    }
    function test_theBarHasThePlaceOfAWindowInEachStrip(data) {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.lens = {
            vertical: data.vertical
        };
        // The screen shows b and c.
        const windows = strip(["a", "b", "c", "d", "e"], -0.5).map(window => Object.assign(window, {
                urgent: ["a", "d", "e"].includes(window.id),
                focused: window.id === "b"
            }));
        map.windows = data.vertical ? windows.map(window => Object.assign(window, {
                y: window.x,
                x: 0,
                w: 1,
                h: 0.5
            })) : windows;
        const stage = makeStage(map);
        const view = findChild(stage, "stage-strip"), bar = findChild(stage, "stage-strip-bar");
        const marks = () => FocusChecks.itemsUnder(bar, node => node.objectName === "stage-strip-urgent" && node.visible);
        tryVerify(() => Math.abs((data.vertical ? view.contentY / view.contentHeight : view.contentX / view.contentWidth) - 0.2) < 0.001, 3000);
        // The dot of a window is at its right top corner: at the end of its part of a horizontal strip, and at the
        // start of its part of a vertical one.
        const expected = data.vertical ? [0, 0.6, 0.8] : [0.2, 0.8, 1];
        compare(marks().length, 3);
        marks().forEach((mark, index) => fuzzyCompare(mark.x + mark.width / 2, bar.width * expected[index], 10));
    }
    // A window behind the front one of its zone has no dot of its own, so the front one has it. The map tells for the
    // zone that one of its windows asks, and the text tells which one.
    function test_aZoneTellsThatAWindowBehindWantsAttention() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 0;
        const inZones = (id, zones, urgent) => ({
                    windowId: id,
                    title: "Window " + id,
                    appId: "org.editor",
                    zoneNumber: 1,
                    zoneIds: zones,
                    x: 0,
                    y: 0,
                    w: 0.5,
                    h: 1,
                    urgent: urgent
                });
        const zones = (second, urgent) => halves("a", second).map((cell, at) => Object.assign(cell, {
                    appId: "org.editor",
                    urgent: urgent[at]
                }));
        const dot = tile => findChild(tile, "stage-window-urgent").visible;
        const behindB = "Editor, windows behind it that need attention: Window b";

        // The zone names the window in front, and only the one behind it asks.
        map.cells = zones("", [true, false]);
        map.windows = [inZones("a", ["zone-1"], false), inZones("b", ["zone-1"], true)];
        const stage = makeStage(map);
        stage.selectedId = "a";
        verify(dot(placeOf(stage, "a")));
        compare(placeOf(stage, "a").Accessible.description, behindB);
        compare(stage.Accessible.description, "Window a, " + behindB);

        // The window that asks comes to the front.
        stage.selectedId = "b";
        tryVerify(() => placeOf(stage, "b") !== null);
        verify(dot(placeOf(stage, "b")));
        compare(placeOf(stage, "b").Accessible.description, "Editor, needs attention");

        // Both ask.
        map.windows = [inZones("a", ["zone-1"], true), inZones("b", ["zone-1"], true)];
        stage.selectedId = "a";
        tryVerify(() => placeOf(stage, "a") !== null);
        compare(placeOf(stage, "a").Accessible.description, "Editor, needs attention, windows behind it that need attention: Window b");

        // A window in two zones, with the other one behind it in the second zone only.
        map.windows = [inZones("a", ["zone-1", "zone-2"], false), inZones("b", ["zone-2"], true)];
        map.cells = zones("b", [false, true]);
        const both = () => FocusChecks.itemsUnder(stage, node => node.objectName === "stage-window" && node.windowId === "a" && node.visible);
        tryVerify(() => both().length === 2);
        const tiles = both().sort((one, other) => one.x - other.x);
        compare(tiles.map(tile => dot(tile)), [false, true]);
        compare(tiles.map(tile => tile.Accessible.description), ["Editor", behindB]);
        compare(stage.Accessible.description, "Window a, " + behindB);
    }
    // The dot of a window behind a tab is on its tab.
    function test_aTabTellsThatItsWindowWantsAttention() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        const asking = ids => strip(["a", "b", "c", "d", "e"]).map((window, at) => Object.assign(window, {
                    urgent: ids.includes(window.id),
                    columnIndex: Math.max(0, at - 1),
                    x: Math.max(0, at - 1) / 2,
                    hidden: at === 1
                }));
        map.windows = asking(["b"]);
        const stage = makeStage(map);
        const view = findChild(stage, "stage-strip");
        const dots = () => FocusChecks.itemsUnder(findChild(stage, "stage-screen"), node => node.objectName === "stage-window-tab-urgent").map(dot => dot.visible);
        const marks = () => FocusChecks.itemsUnder(findChild(stage, "stage-strip-bar"), node => node.objectName === "stage-strip-urgent" && node.visible);
        const group = placeOf(stage, "a");
        compare(dots(), [false, true]);
        compare(marks().length, 0);
        const tab = FocusChecks.itemsUnder(group, node => node.objectName === "stage-window-tab")[1];
        compare(tab.Accessible.description, "Needs attention");
        compare(group.Accessible.description, "Window, tabs that need attention: Window b");
        verify(!findChild(group, "stage-window-urgent").visible);
        // The bar of the tabs does not cut the dot.
        const dot = findChild(tab, "stage-window-tab-urgent"), tabs = findChild(group, "stage-window-tabs");
        verify(dot.mapToItem(tabs, 0, 0).y >= 0);
        verify(dot.mapToItem(tabs, dot.width, 0).x <= tabs.width);
        // The column goes out of view, so the bar of the strip tells it.
        keyClick(Qt.Key_End);
        tryVerify(() => Math.abs(view.contentX - view.width) < 1, 3000);
        compare(marks().map(mark => mark.Accessible.name), ["Window b needs attention"]);
        // The window in front has the dot itself.
        map.windows = asking(["a"]);
        compare(dots(), [false, false]);
        verify(findChild(placeOf(stage, "a"), "stage-window-urgent").visible);
    }
    // The menu of a tab is the menu of its window, not of the one that shows.
    function test_aTabHasTheMenuOfItsWindow_data() {
        return [
            {
                tag: "mouse",
                touch: false
            },
            {
                tag: "finger",
                touch: true
            }
        ];
    }
    function test_aTabHasTheMenuOfItsWindow(data) {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        const windows = strip(["a", "b", "c"]);
        windows[1].columnIndex = 0;
        windows[1].x = 0;
        windows[1].hidden = true;
        map.windows = windows;
        const stage = makeStage(map);
        const menu = findChild(stage, "stage-menu");
        placeOf(stage, "a");
        const tab = FocusChecks.itemsUnder(findChild(stage, "stage-screen"), node => node.objectName === "stage-window-tab" && node.visible)[1];
        const at = centerOf(tab, stage);
        if (data.touch)
            longTouch(stage, at);
        else
            mouseClick(stage, at.x, at.y, Qt.RightButton);
        tryVerify(() => menu.shown);
        compare(menu.windowId, "b");
        compare(stage.selectedId, "b");
    }
    // The ground has a place to press beside the parts, also with a finger, in each mode.
    function test_aTapOnTheGroundClosesTheStage_data() {
        return [-1, 0, 1, 2].map(mode => ({
                    tag: "mode " + mode,
                    mode: mode
                }));
    }
    function test_aTapOnTheGroundClosesTheStage(data) {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = data.mode;
        if (data.mode === 2)
            map.windows = strip(["a", "b", "c"]);
        else if (data.mode >= 0)
            map.cells = halves("a", "b");
        const stage = makeStage(map);
        const spy = createTemporaryObject(closeSpyComponent, testCase, {
            target: stage
        });
        const y = stage.height - Design.Metrics.pageMargin / 2;
        const touch = touchEvent(stage);
        touch.press(1, stage, stage.width / 2, y).commit();
        touch.release(1, stage, stage.width / 2, y).commit();
        compare(spy.count, 1);
        // A tap on a window does not go to the ground.
        if (data.mode >= 0) {
            const window = placeOf(stage, "b");
            touch.press(1, window, window.width / 2, window.height / 2).commit();
            touch.release(1, window, window.width / 2, window.height / 2).commit();
            compare(stage.selectedId, "b");
            compare(spy.count, 1);
        }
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
        const remove0 = findChild(findChild(stage, "stage-workspace-0"), "stage-remove-workspace");
        const remove1 = findChild(findChild(stage, "stage-workspace-1"), "stage-remove-workspace");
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

        const nextRemove0 = findChild(findChild(stage, "stage-workspace-0"), "stage-remove-workspace");
        const nextRemove1 = findChild(findChild(stage, "stage-workspace-1"), "stage-remove-workspace");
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
        mouseMove(nextRemove1, nextRemove1.width * 0.5, nextRemove1.height * 0.5);
        tryCompare(nextRemove1.contentItem, "opacity", 1);
        mouseClick(nextRemove1, nextRemove1.width * 0.5, nextRemove1.height * 0.5, Qt.LeftButton);
        compare(workspaces.removedCalls, ["build"]);
        compare(workspaces.switchedCalls.length, 0);

        // Clicking the workspace card body still switches to it.
        mouseClick(ws1, ws1.width * 0.5, ws1.height * 0.5, Qt.LeftButton);
        compare(workspaces.switchedCalls, ["build"]);
    }
    // The button that removes a workspace covers its picture, so it shows for the pointer, the keyboard and a finger.
    function test_theRemoveButtonShowsWhenItIsNeeded() {
        const map = createTemporaryObject(mapComponent, testCase);
        const workspaces = createTemporaryObject(workspacesComponent, testCase);
        workspaces.model = workspaces.model.map(entry => Object.assign({}, entry, {
                canRemove: true
            }));
        const stage = makeStage(map, {
            workspaces: workspaces
        });
        const card = findChild(stage, "stage-workspace-1");
        const remove = findChild(card, "stage-remove-workspace");
        const other = findChild(findChild(stage, "stage-workspace-0"), "stage-remove-workspace");
        card.button.hoverEnabled = true;
        remove.hoverEnabled = true;
        mouseMove(stage, stage.width - 1, stage.height - 1);
        tryCompare(remove.contentItem, "opacity", 0);
        mouseMove(card.button, 20, 60);
        tryCompare(remove.contentItem, "opacity", 1);
        compare(other.contentItem.opacity, 0);
        mouseMove(stage, stage.width - 1, stage.height - 1);
        tryCompare(remove.contentItem, "opacity", 0);
        // The keyboard.
        card.button.forceActiveFocus(Qt.TabFocusReason);
        compare(remove.contentItem.opacity, 1);
        remove.forceActiveFocus(Qt.TabFocusReason);
        compare(remove.contentItem.opacity, 1);
        stage.forceActiveFocus();
        compare(remove.contentItem.opacity, 0);
        // The first tap of a finger is for the workspace, because the button did not show. The next one removes it.
        const at = centerOf(remove, stage);
        const tap = () => {
            const finger = touchEvent(stage);
            finger.press(1, stage, at.x, at.y).commit();
            finger.release(1, stage, at.x, at.y).commit();
        };
        tap();
        compare(workspaces.switchedCalls, ["build"]);
        compare(workspaces.removedCalls, []);
        compare(remove.contentItem.opacity, 1);
        // A double tap does not remove the workspace that its first tap opens.
        tap();
        compare(workspaces.removedCalls, []);
        // The button stays while the stage draws the next frames.
        wait(Application.styleHints.mouseDoubleClickInterval + 50);
        compare(remove.contentItem.opacity, 1);
        compare(remove.background.opacity, 1);
        tap();
        compare(workspaces.removedCalls, ["build"]);
        // The buttons stay while a finger is down and moves, and after it.
        const finger = touchEvent(stage);
        finger.press(1, stage, 10, stage.height - 10).commit();
        for (const x of [20, 40, 60]) {
            finger.move(1, stage, x, stage.height - 10).commit();
            wait(40);
            compare(remove.contentItem.opacity, 1);
        }
        finger.release(1, stage, 60, stage.height - 10).commit();
        wait(80);
        compare(remove.contentItem.opacity, 1);
        // One of two fingers goes up, and the other one moves.
        const both = touchEvent(stage), low = stage.height - 10;
        both.press(1, stage, 10, low).commit();
        both.stationary(1).press(2, stage, 100, low).commit();
        both.release(1, stage, 10, low).stationary(2).commit();
        for (const x of [120, 140, 160]) {
            both.move(2, stage, x, low).commit();
            wait(40);
            compare(remove.contentItem.opacity, 1);
        }
        both.release(2, stage, 160, low).commit();
        wait(80);
        compare(remove.contentItem.opacity, 1);
        // The mouse is back.
        mouseMove(stage, stage.width - 1, stage.height - 1);
        mouseMove(stage, stage.width - 3, stage.height - 3);
        tryCompare(remove.contentItem, "opacity", 0);
        // A screen reader finds the button and presses it also when it does not show.
        compare(remove.opacity, 1);
        const switches = workspaces.switchedCalls.length;
        remove.Accessible.pressAction();
        compare(workspaces.removedCalls, ["build", "build"]);
        compare(workspaces.switchedCalls.length, switches);
        // The second tap of a double tap is on the button, and the first one was beside it.
        const removals = workspaces.removedCalls.length;
        const beside = card.button.mapToItem(stage, 20, 60), first = touchEvent(stage);
        first.press(1, stage, beside.x, beside.y).commit();
        first.release(1, stage, beside.x, beside.y).commit();
        compare(remove.contentItem.opacity, 1);
        tap();
        compare(workspaces.removedCalls.length, removals);
        wait(Application.styleHints.mouseDoubleClickInterval + 50);
        tap();
        compare(workspaces.removedCalls.length, removals + 1);
    }
    function test_aDragToAWorkspaceIgnoresItsButtons() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.cells = halves("a", "b");
        const workspaces = createTemporaryObject(workspacesComponent, testCase, {
            canCreateWorkspace: true,
            model: ["Develop", "Build"].map((name, at) => ({
                        name: name,
                        workspaceId: name.toLowerCase(),
                        isActive: at === 0,
                        canRemove: true
                    }))
        });
        const stage = makeStage(map, {
            workspaces: workspaces
        });
        const ws1 = findChild(stage, "stage-workspace-1"), remove = findChild(ws1, "stage-remove-workspace"), add = findChild(stage, "stage-add-workspace");
        const end = centerOf(remove, stage);
        dragTo(stage, centerOf(placeOf(stage, "a"), stage), end);
        verify(!add.enabled && !remove.enabled);
        remove.Accessible.pressAction();
        compare(workspaces.removedCalls.length, 0);
        verify(ws1.dropTarget);
        mouseRelease(stage, end.x, end.y, Qt.LeftButton);
        compare(map.movedToDesktopCalls.length, 1);
        compare(workspaces.removedCalls.length, 0);
        verify(add.enabled && remove.enabled);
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
        const remove1 = findChild(findChild(stage, "stage-workspace-1"), "stage-remove-workspace");
        const ws1 = findChild(stage, "stage-workspace-1").button;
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
    // The live pictures run only while the stage is open, and only for the parts in view.
    function test_theLivePicturesRunOnlyWhileTheStageIsOpen() {
        const map = createTemporaryObject(mapComponent, testCase);
        map.mode = 2;
        map.windows = strip(["a", "b", "c", "d"]);
        const stage = makeStage(map, {
            screenName: "DP-1"
        });
        const live = id => findChild(placeOf(stage, id), "stage-window-thumbnail");
        verify(live("a").active);
        verify(!live("d").active, "the window is off the screen");
        verify(findChild(placeOf(stage, "a"), "stage-window-icon").visible, "the icon stands in for the picture");
        const current = findChild(findChild(stage, "stage-workspace-0"), "stage-workspace-output");
        const other = findChild(findChild(stage, "stage-workspace-1"), "stage-workspace-output");
        compare(current.screenName, "DP-1");
        verify(current.active);
        verify(!other.active);
        stage.open = false;
        verify(!live("a").active);
        verify(!current.active);
    }
}
