// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// BarHost's pane state machine: the three pane sources (the host pane, the
// map pane and the engine-placed external pane) collapse into the `_*Eff`
// properties every visual in the bar reads, and the focus latch has to be
// recaptured whenever any of them moves. That machinery had no coverage at
// all, which is where both of this file's highest-severity defects lived.
//
// BarHost is a PanelWindow. It is never shown here: the properties under
// test are plain QML state, and showing it would need a live compositor.

import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Design as Design
import Phosphor.Shell
import Phosphor.Theme

TestCase {
    id: testCase

    name: "BarPaneState"

    // A PlacementMapScreen stand-in. BarHost only asks it for the focused
    // cell, so the latch can be driven by writing this.
    Component {
        id: fakeMapComp

        QtObject {
            property string focused: "cell-a"

            // The fake has to carry the parts of PlacementMapScreen that the
            // bar actually reads, or it silently exercises a different
            // contract than production. The overflow counters are ints on the
            // real type; leaving them off makes every binding that reads them
            // assign `undefined` to an int.
            property int overflowLeft: 0
            property int overflowRight: 0
            property int mode: 0
            // The navigator of the map pane reads the cells and the current
            // desktop.
            property var cells: []
            property int currentDesktop: 0

            // PlacementMapScreen emits this whenever its cells move; BarHost
            // has a Connections block on it, which warns if the target does
            // not carry the signal.
            signal changed

            function focusedCellId() {
                return focused;
            }

            // An external pane opens over the rect of its cell.
            function cellRect(id) {
                return Qt.rect(0, 0, 100, 30);
            }

            // The map pane asks for the menu when it opens.
            function refreshMenu() {
            }
        }
    }

    Component {
        id: hostComp

        BarHost {}
    }

    function makeHost() {
        const map = createTemporaryObject(fakeMapComp, testCase);
        const host = createTemporaryObject(hostComp, testCase, {
            "placementMap": map
        });
        verify(host, "BarHost instantiates");
        return {
            "host": host,
            "map": map
        };
    }

    function test_either_pane_source_opens_the_effective_pane() {
        const host = makeHost().host;
        verify(!host._paneOpenEff, "closed to begin with");
        host.paneOpen = true;
        verify(host._paneOpenEff);
        host.paneOpen = false;
        verify(!host._paneOpenEff);
        host.mapPaneOpen = true;
        verify(host._paneOpenEff, "the map pane opens it too");
        host.mapPaneOpen = false;
        verify(!host._paneOpenEff);
    }

    function test_the_map_pane_is_never_external_and_owns_the_anchor() {
        const host = makeHost().host;
        host.paneAnchor = "chip";
        host.paneExternal = true;
        host.paneWidth = 300;
        host.mapPaneWidth = 700;
        compare(host._paneExternalEff, true);
        compare(host._paneAnchorEff, "chip");
        compare(host._paneWidthEff, 300);
        // The map pane is drawn inline under its chip, so it overrides all
        // three no matter what the host pane asked for.
        host.mapPaneOpen = true;
        compare(host._paneExternalEff, false, "the map pane is never a toplevel");
        compare(host._paneAnchorEff, "placementmap");
        compare(host._paneWidthEff, 700);
    }

    function test_opening_the_host_pane_closes_the_map_pane() {
        const host = makeHost().host;
        host.mapPaneOpen = true;
        host.paneOpen = true;
        verify(!host.mapPaneOpen, "the two panes are the same surface, so only one is up");
        verify(host._paneOpenEff);
    }

    // The user goes back to the windows, and a right click on the chip opens the layouts again.
    function test_the_layouts_open_again_after_the_back_button() {
        const host = makeHost().host;
        host._openMap(true);
        tryCompare(host, "_mapPaneDisplayed", true);
        const menu = findChild(host, "map-pane-menu");
        verify(menu, "the map shows");
        const shows = () => findChild(host, "map-pane-header").canGoBack;
        verify(shows());
        findChild(host, "map-pane-header").back();
        verify(!shows());
        host._openMap(true);
        verify(shows());
    }

    function test_the_map_pane_hears_that_there_is_no_overview() {
        const host = makeHost().host;
        host.mapPaneOpen = true;
        tryCompare(host, "_mapPaneDisplayed", true);
        // Nothing shows in this test case. The test of the pane checks the button itself.
        let pane = findChild(host, "map-pane-overview");
        while (pane && pane.overviewAvailable === undefined)
            pane = pane.parent;
        verify(pane && pane !== host);
        compare(pane.overviewAvailable, true);
        host.overviewAvailable = false;
        compare(pane.overviewAvailable, false);
    }

    function test_map_width_stays_latched_during_close() {
        const host = makeHost().host;
        host.mapPaneOpen = true;
        tryCompare(host, "_mapPaneDisplayed", true);
        compare(host._paneWidthEff, host.mapPaneWidth);
        host.mapPaneOpen = false;
        verify(host._mapPaneDisplayed, "the map surface is still displayed while closing");
        compare(host._paneWidthEff, host.mapPaneWidth, "closing keeps the map width");
    }

    function test_the_focus_latch_is_recaptured_on_every_pane_move() {
        // The latch records which cell had focus when the pane opened. On a
        // map-pane to host-pane swap the surface stays up, so `_paneOpenEff`
        // never moves and the latch would keep the cell from the pane before
        // it unless each source recaptures on its own.
        const s = makeHost();
        const host = s.host;
        s.map.focused = "cell-a";
        host.mapPaneOpen = true;
        compare(host._focusAtOpen, "cell-a");

        // Focus moves on while the map pane is up, then the host pane takes
        // over the same surface.
        s.map.focused = "cell-b";
        host.paneOpen = true;
        verify(!host.mapPaneOpen, "the swap happened");
        verify(host._paneOpenEff, "the surface never went down");
        compare(host._focusAtOpen, "cell-b", "the latch followed the swap");

        // Becoming an engine-placed toplevel is another move of the same pane.
        s.map.focused = "cell-c";
        host.paneExternal = true;
        compare(host._focusAtOpen, "cell-c");

        // Closing clears it rather than leaving the last cell latched.
        host.paneOpen = false;
        compare(host._focusAtOpen, "");
    }

    function test_an_external_pane_adopts_a_cell_focused_after_it_opened() {
        // The pane follows the cell the user focuses WHILE it is open, but
        // only once, and only when it is a real toplevel: the inline pane is
        // drawn under its chip and has no cell to ride.
        const s = makeHost();
        const host = s.host;
        s.map.focused = "cell-a";
        host.paneExternal = true;
        host.paneOpen = true;
        compare(host._focusAtOpen, "cell-a");
        compare(host._paneCellId, "", "the cell focused AT open is not adopted");

        s.map.focused = "cell-b";
        s.map.changed();
        compare(host._paneCellId, "cell-b");

        // Already latched: a later move does not drag the pane along.
        s.map.focused = "cell-c";
        s.map.changed();
        compare(host._paneCellId, "cell-b", "the pane stays on the cell it took");
    }

    function test_an_inline_pane_never_adopts_a_cell() {
        const s = makeHost();
        const host = s.host;
        s.map.focused = "cell-a";
        host.paneExternal = false;
        host.paneOpen = true;
        s.map.focused = "cell-b";
        s.map.changed();
        compare(host._paneCellId, "", "an inline pane rides no cell");
    }

    Component {
        id: sampleDrawerComp

        Item {
            property string tag: "default"
            implicitWidth: 260
            implicitHeight: 180
        }
    }

    function test_drawer_opens_and_switches_chips_without_closing() {
        const host = makeHost().host;
        host.width = 1280;
        host.height = 720;
        verify(!host._shellBodyOpen, "drawer closed initially");
        host.drawerId = "clock";
        host.drawerAnchor = "clock";
        host.drawerProps = {
            "tag": "first"
        };
        host.drawerContent = sampleDrawerComp;
        verify(host._shellBodyOpen, "drawer opens on first chip");
        compare(host._mountedDrawerItem.tag, "first");
        compare(host.inputRegion.length, 1);
        compare(host.inputRegion[0].height, 720);

        // Switch to another chip while open: ShellBody stays open and mounts new content.
        host.drawerProps = {
            "tag": "second"
        };
        host.drawerAnchor = "controlcenter";
        host.drawerId = "controlcenter";
        verify(host._shellBodyOpen, "drawer remains open across chip switch");
        compare(host._mountedDrawerItem.tag, "second");

        // Click-through OSD keeps inputRegion strictly on the bar band.
        host.drawerInteractive = false;
        host.drawerKeyboard = false;
        host.drawerDismissOnOutsideClick = false;
        host.drawerId = "osd";
        compare(host.inputRegion.length, 1);
        compare(host.inputRegion[0], host.bandRect);
    }

    Component {
        id: requiredPropDrawerComp

        Item {
            required property string token
            implicitWidth: 200
            implicitHeight: 160
        }
    }

    function test_drawer_mounts_component_with_required_property() {
        const host = makeHost().host;
        host.width = 1280;
        host.height = 720;
        host.drawerProps = {
            "token": "ok"
        };
        host.drawerAnchor = "power";
        host.drawerContent = requiredPropDrawerComp;
        host.drawerId = "power";
        verify(host._mountedDrawerItem !== null, "component with required property mounts cleanly");
        compare(host._mountedDrawerItem.token, "ok");
    }

    property int countedCreations: 0

    Component {
        id: countedDrawerCompA

        Item {
            property string tag: "a"
            implicitWidth: 260
            implicitHeight: 180
            Component.onCompleted: testCase.countedCreations += 1
        }
    }

    Component {
        id: countedDrawerCompB

        Item {
            required property string token
            implicitWidth: 220
            implicitHeight: 160
            Component.onCompleted: testCase.countedCreations += 1
        }
    }

    function test_atomic_drawer_spec_instantiates_once_per_switch() {
        testCase.countedCreations = 0;
        const host = makeHost().host;
        host.width = 1280;
        host.height = 720;
        host.drawerSpec = {
            "id": "clock",
            "anchor": "clock",
            "content": countedDrawerCompA,
            "props": {
                "tag": "one"
            },
            "interactive": true,
            "keyboard": true,
            "dismissOnOutsideClick": true,
            "revision": 1
        };
        compare(testCase.countedCreations, 1, "initial open creates panel once");
        compare(host._mountedDrawerItem.tag, "one");

        // Switch atomically to a different component with a required property.
        host.drawerSpec = {
            "id": "power",
            "anchor": "power",
            "content": countedDrawerCompB,
            "props": {
                "token": "two"
            },
            "interactive": true,
            "keyboard": true,
            "dismissOnOutsideClick": true,
            "revision": 2
        };
        compare(testCase.countedCreations, 2, "chip switch instantiates target exactly once");
        compare(host._mountedDrawerItem.token, "two");

        // Same id + component with updated props does not recreate.
        host.drawerSpec = {
            "id": "power",
            "anchor": "power",
            "content": countedDrawerCompB,
            "props": {
                "token": "three"
            },
            "interactive": true,
            "keyboard": true,
            "dismissOnOutsideClick": true,
            "revision": 3
        };
        compare(testCase.countedCreations, 2, "prop update reuses mounted item");
        compare(host._mountedDrawerItem.token, "three");
    }

    // The body sets its height to 0 when a panel opens in the last part of a
    // closing motion. The new panel must stay.
    function test_a_drawer_that_opens_at_the_end_of_a_close_keeps_its_content() {
        const host = makeHost().host;
        host.width = 1920;
        for (let i = 0; i < 3; ++i) {
            host.drawerSpec = drawer();
            verify(host._mountedDrawerItem !== null, "the drawer has content");
            tryVerify(() => host._bodyHeight > 100);
            verify(host._mountedDrawerItem !== null, "the drawer keeps its content");
            host.drawerSpec = null;
            // The motion passes 0 and comes back, so this waits for a small height.
            // It looks at each frame, because the part is short.
            const closing = () => host._bodyHeight > 0 && host._bodyHeight <= 0.5;
            for (let n = 0; n < 3000 && !closing(); ++n)
                wait(1);
            verify(closing(), "the end of the closing motion");
        }
    }

    function test_a_drawer_with_no_content_goes_after_the_close() {
        const host = makeHost().host;
        host.width = 1920;
        host.drawerSpec = drawer();
        tryVerify(() => host._bodyHeight > 100);
        host.drawerSpec = Object.assign(drawer(), {
            "content": null
        });
        tryVerify(() => host._mountedDrawerItem === null);
    }

    function test_point_in_rect_guards_inside_drawer_clicks() {
        const host = makeHost().host;
        host.width = 1280;
        host.height = 720;
        host.drawerSpec = {
            "id": "clock",
            "anchor": "clock",
            "content": sampleDrawerComp,
            "props": {
                "tag": "open"
            },
            "interactive": true,
            "keyboard": true,
            "dismissOnOutsideClick": true,
            "revision": 1
        };
        const dr = host._drawerScreenRect;
        verify(dr.width > 0 && dr.height > 0);
        verify(host._pointInRect(Qt.point(dr.x + dr.width / 2, dr.y + dr.height / 2), dr), "center of drawer is inside");
        verify(!host._pointInRect(Qt.point(5, host.height - 5), dr), "far corner is outside drawer");
    }

    function test_narrow_bar_flag_follows_width() {
        const host = makeHost().host;
        host.width = 1280;
        verify(!host.narrow, "wide bar is not narrow");
        host.width = 640;
        verify(host.narrow, "bar below 760 px is narrow");
    }

    // Widgets of a fixed width for each id of the bar layout. A widget with
    // `activated` relays it, as the registry of a shell does.
    Component {
        id: wideWidgetComp

        Item {
            property int activations: 0
            property bool raised: false

            signal activated

            implicitWidth: 120
            implicitHeight: 20
            onActivated: ++activations
        }
    }
    QtObject {
        id: wideRegistry

        readonly property string openPanelId: ""
        readonly property real openPanelAnchorX: -1
        readonly property string openPanelScreen: ""

        function createWidgetFor(id, parent) {
            return wideWidgetComp.createObject(parent);
        }
    }

    // BAR-14: each region has its own More chip, and a panel of a hidden widget
    // opens from the chip of its region.
    function test_each_region_folds_into_its_own_chip() {
        const host = createTemporaryObject(hostComp, testCase, {
            "_barRegistry": wideRegistry,
            "leftGroups": [["launcher", "workspaces", "placementmap", "focusedapp"]],
            "centerGroups": [["clock"]],
            "rightGroups": [["media", "tray", "systemmetrics", "controlcenter", "notification", "power"]]
        });
        host.width = 840;
        host.height = 720;
        tryVerify(() => host._hidingRegion("placementmap") !== null);
        compare(host._hidingRegion("focusedapp"), null, "the focused app goes away with no row in a menu");
        const left = host._hidingRegion("placementmap");
        const right = host._hidingRegion("media");
        verify(left && right && left !== right);
        verify(!left.hiddenIds.includes("launcher"), "the left part keeps its first widgets");
        verify(!right.hiddenIds.includes("power"), "the right part keeps its last widgets");
        compare(right.keepIds, ["notification", "controlcenter", "power"], "the bell folds before the status");
        verify(left.hiddenIds.includes("focusedapp"));
        compare(host._sourceFor("placementmap"), left.moreChip);
        compare(host._sourceFor("media"), right.moreChip);

        const shown = ["launcher", "clock", "power"].map(id => host._cellFor(id).widget);
        verify(shown.every(widget => !widget.raised));
        left.overflowRequested();
        verify(host._overflowOpen);
        verify(shown.every(widget => widget.raised), "each region tells its widgets that the bar is raised");
        compare(host._drawerSourceItem, left.moreChip);
        verify(left.overflowOpen && !right.overflowOpen);
        right.overflowRequested();
        verify(host._overflowOpen, "the other chip switches the menu and does not close it");
        compare(host._drawerSourceItem, right.moreChip);
        right.overflowRequested();
        verify(!host._overflowOpen);

        // The drawer goes with its chip when a widget before the chip grows.
        left.overflowRequested();
        const body = findChild(host, "shellBody");
        verify(body);
        tryVerify(() => Math.abs(body._x - host._drawerScreenRect.x) < 1);
        const before = host._drawerScreenRect.x;
        const hidden = left.hiddenIds;
        left.cellFor("launcher").widget.implicitWidth = 150;
        compare(left.hiddenIds, hidden, "the chip moves only while no other widget folds");
        tryVerify(() => host._drawerScreenRect.x > before + 20);
        tryVerify(() => Math.abs(body._x - host._drawerScreenRect.x) < 1);
        left.overflowRequested();
        verify(!host._overflowOpen);

        // A row of the menu opens the widget of this bar.
        right.overflowRequested();
        host._activateHidden("media", true);
        verify(!host._overflowOpen);
        compare(host._cellFor("media").widget.activations, 1);
        left.overflowRequested();
        host._activateHidden("workspaces", true);
        verify(host.mapPaneOpen, "the map pane has the workspaces");
        host.mapPaneOpen = false;

        // The menu closes when all the widgets fit again.
        left.overflowRequested();
        host.width = 3000;
        tryVerify(() => left.hiddenIds.length === 0);
        verify(!host._overflowOpen);
    }

    // A widget that opens its panel from an icon inside it, as the tray does.
    Component {
        id: iconWidgetComp

        Item {
            readonly property Item requestAnchor: icon

            implicitWidth: 60
            implicitHeight: 20

            Row {
                Item {
                    width: 20
                    height: 20
                }
                Item {
                    id: icon

                    width: 20
                    height: 20
                }
            }
        }
    }
    // Takes the room that is left, so its region always has the same width.
    Component {
        id: fillingWidgetComp

        Item {
            property real maximumWidth: 0
            readonly property real minimumWidth: 20

            implicitWidth: Math.max(minimumWidth, maximumWidth)
            implicitHeight: 20
        }
    }
    QtObject {
        id: iconRegistry

        readonly property string openPanelId: ""
        readonly property real openPanelAnchorX: -1
        readonly property string openPanelScreen: ""

        function createWidgetFor(id, parent) {
            return (id === "tray" ? iconWidgetComp : id === "focusedapp" ? fillingWidgetComp : wideWidgetComp).createObject(parent);
        }
    }
    Component {
        id: stageComp

        Item {
            width: 1600
            height: 720
        }
    }
    function test_the_drawer_follows_an_icon_inside_a_widget() {
        const host = createTemporaryObject(hostComp, testCase, {
            "_barRegistry": iconRegistry,
            "leftGroups": [["launcher", "tray", "focusedapp"]],
            "centerGroups": [["clock"]],
            "rightGroups": [["power"]]
        });
        host.width = 1600;
        host.height = 720;
        // The window of the host does not show, and a layout gives its items a size only in a
        // window that shows. So the body goes into the window of the test.
        const body = findChild(host, "shellBody");
        const stage = createTemporaryObject(stageComp, testCase);
        stage.parent = testCase.Window.window.contentItem;
        const home = body.parent;
        body.parent = stage;
        tryVerify(() => host._cellFor("tray").width > 0);
        host.drawerSpec = {
            "id": "tray",
            "anchor": "tray",
            "content": sampleDrawerComp,
            "props": {
                "tag": "open"
            },
            "interactive": true,
            "keyboard": true,
            "dismissOnOutsideClick": true,
            "revision": 1
        };
        const icon = host._cellFor("tray").widget.requestAnchor;
        tryCompare(host, "_drawerSourceItem", icon);
        const off = () => Math.abs(icon.mapToItem(body, icon.width / 2, 0).x - host._drawerScreenRect.x - host._drawerScreenRect.width / 2);
        tryVerify(() => off() <= 1);
        const before = host._drawerScreenRect.x;
        for (const width of [160, 200, 140]) {
            host._cellFor("launcher").widget.implicitWidth = width;
            tryVerify(() => Math.abs(host._drawerScreenRect.x - before - width + 120) <= 1, 5000, "the launcher is " + width + " px wide");
            tryVerify(() => off() <= 1);
            tryVerify(() => Math.abs(body._x - host._drawerScreenRect.x) < 1);
        }
        body.parent = home;
    }

    // The menu of a field in a drawer is in the overlay of the window, and not in the drawer.
    function test_the_menu_of_a_field_closes_with_the_drawer() {
        const host = makeHost().host;
        host.width = 1600;
        host.height = 720;
        const body = findChild(host, "shellBody");
        const stage = createTemporaryObject(stageComp, testCase);
        stage.parent = testCase.Window.window.contentItem;
        const home = body.parent;
        body.parent = stage;
        const spec = drawer();
        spec.content = fieldDrawerComp;
        host.drawerSpec = spec;
        tryVerify(() => host._bodyHeight > 100);
        const content = host._mountedDrawerItem;
        content.menu.open(Qt.point(0, 0));
        verify(content.menu.isOpen());
        host.drawerSpec = null;
        // The drawer still closes.
        compare(host._mountedDrawerItem, content);
        verify(host._bodyHeight > 100);
        verify(!content.menu.isOpen());
        tryVerify(() => host._mountedDrawerItem === null);
        body.parent = home;
    }

    Component {
        id: fieldDrawerComp

        FocusScope {
            property alias menu: menu

            implicitWidth: 300
            implicitHeight: 200

            TextInput {
                id: field

                width: 200
                height: 30
                focus: true
                Component.onCompleted: forceActiveFocus()

                Design.FieldMenu {
                    id: menu

                    editor: field
                }
            }
        }
    }

    // BAR-20: the distance from the edge is the space on all the outer sides.
    function test_the_inset_moves_every_outer_side() {
        const host = makeHost().host;
        host.width = 1280;
        host.height = 720;
        const saved = Appearance.settings.barInset;
        const edge = Appearance.settings.edge;
        try {
            for (const side of ["top", "bottom"]) {
                AppearanceStore.setValue("edge", side);
                // Numbers: a rect that is read from a property follows the property.
                const outer = () => side === "top" ? host.bandRect.y : host.height - host.bandRect.y - host.bandRect.height;
                AppearanceStore.setValue("barInset", 6);
                const near = [host.bandRect.x, outer(), host.thickness];
                AppearanceStore.setValue("barInset", 26);
                compare(host.bandRect.x - near[0], 20);
                compare(outer() - near[1], 20, side + ": the space at the screen edge follows");
                compare(host.thickness - near[2], 20, side + ": the windows keep their distance");
            }
        } finally {
            AppearanceStore.setValue("barInset", saved);
            AppearanceStore.setValue("edge", edge);
        }
    }

    function test_the_latch_is_empty_without_a_map() {
        const host = createTemporaryObject(hostComp, testCase);
        verify(host);
        host.paneOpen = true;
        compare(host._focusAtOpen, "", "no map means nothing to latch, not a crash");
    }

    // The band is one shape with a drawer that the user opened, so the surface
    // of the bar rises to the Overlay layer with it. A transient panel (an OSD
    // or a toast) never brings the band over a fullscreen window.
    function test_the_bar_rises_for_what_the_user_opened() {
        const host = makeHost().host;
        host.width = 1280;
        host.height = 720;
        compare(host.panelLayer, PanelWindow.LayerTop);
        verify(!host.raised, "a closed bar rests on the Top layer");

        host.drawerSpec = drawer();
        verify(host.raised, "a drawer raises the bar");
        tryVerify(() => host._bodyHeight > 100);
        host.drawerSpec = null;
        verify(host.raised, "the bar stays raised while the drawer closes");
        tryVerify(() => !host.raised, 3000, "the bar goes back to the Top layer once the drawer has closed");

        // Each body also after a transient panel that took its place.
        for (const body of ["_overflowOpen", "mapPaneOpen", "paneOpen"]) {
            for (let round = 0; round < 3; ++round) {
                host[body] = true;
                verify(host.raised, body + " raises the bar");
                compare(host.ownBodyOpen, body !== "paneOpen");
                tryVerify(() => host._bodyHeight > 5);
                host[body] = false;
                verify(host.raised, body + " keeps the bar raised while it closes");
                verify(!host.ownBodyOpen);
                tryVerify(() => !host.raised, 3000, "the bar goes back to the Top layer once the body has closed");
                host[body] = true;
                host.drawerSpec = transientPanel("osd", false);
                host[body] = false;
                verify(!host.raised);
                host.drawerSpec = null;
                tryVerify(() => host._bodyHeight <= 0.5);
            }
        }
    }

    SignalSpy {
        id: raisedSpy

        signalName: "raisedChanged"
    }

    SignalSpy {
        id: keyboardSpy

        signalName: "keyboardFocusChanged"
    }

    // The engine sends each change of the layer and of the keyboard mode to the
    // compositor at once, so a value for a moment counts too.
    function test_a_transient_panel_sends_no_layer_and_no_keyboard_change_data() {
        return [
            {
                "tag": "on screen",
                "covered": false
            },
            {
                "tag": "covered",
                "covered": true
            }
        ];
    }

    function test_a_transient_panel_sends_no_layer_and_no_keyboard_change(data) {
        const host = makePair().host;
        host.covered = data.covered;
        raisedSpy.target = host;
        keyboardSpy.target = host;
        raisedSpy.clear();
        keyboardSpy.clear();
        for (const spec of [transientPanel("osd", false), transientPanel("toast", true), null, transientPanel("toast", true), null])
            host.drawerSpec = spec;
        compare(raisedSpy.count, 0);
        compare(keyboardSpy.count, 0);
        raisedSpy.target = null;
        keyboardSpy.target = null;
    }

    // The map goes at once when a panel takes its place, so the panel has its
    // own size from the start.
    function test_a_panel_does_not_take_the_size_of_the_map_data() {
        return [
            {
                "tag": "on screen",
                "covered": false
            },
            {
                "tag": "covered",
                "covered": true
            }
        ];
    }

    function test_a_panel_does_not_take_the_size_of_the_map(data) {
        const {
            host,
            surface
        } = makePair();
        host.covered = data.covered;
        host.mapPaneOpen = true;
        tryVerify(() => host._bodyHeight > 100);
        host.drawerSpec = transientPanel("toast", true);
        verify(!host.mapPaneOpen);
        compare(host.drawerContentWidth, 260);
        compare(host.drawerContentHeight, 180);
        const region = data.covered ? surface.inputRegion[0] : host.inputRegion[1];
        compare(region.width, 260);
        compare(region.height, 180);
    }

    function test_a_transient_panel_does_not_raise_the_bar_data() {
        return [
            {
                "tag": "OSD, covered band",
                "id": "osd",
                "interactive": false,
                "covered": true
            },
            {
                "tag": "toast, covered band",
                "id": "toast",
                "interactive": true,
                "covered": true
            },
            {
                "tag": "OSD in the bar",
                "id": "osd",
                "interactive": false,
                "covered": false
            }
        ];
    }

    function test_a_transient_panel_does_not_raise_the_bar(data) {
        const host = makePair().host;
        host.covered = data.covered;
        host.drawerSpec = transientPanel(data.id, data.interactive);
        verify(host._shellBodyOpen);
        verify(!host.raised, "the open panel does not raise the bar");
        tryVerify(() => host._bodyHeight > 100);
        verify(!host.raised);
        host.drawerSpec = null;
        verify(!host.raised, "the closing panel does not raise the bar");
        tryVerify(() => host._bodyHeight <= 0.5);

        // A drawer that takes the place of the panel raises the bar, and a panel
        // that comes while that drawer closes does not hold the bar up.
        host.drawerSpec = transientPanel(data.id, data.interactive);
        host.drawerSpec = drawer();
        verify(host.raised);
        tryVerify(() => host._bodyHeight > 100);
        host.drawerSpec = null;
        verify(host.raised);
        host.drawerSpec = transientPanel(data.id, data.interactive);
        verify(!host.raised);
        host.drawerSpec = null;
        verify(!host.raised);
    }

    function drawer(): var {
        return {
            "id": "controlcenter",
            "anchor": "controlcenter",
            "content": sampleDrawerComp,
            "props": {}
        };
    }

    function transientPanel(id: string, interactive: bool): var {
        return {
            "id": id,
            "anchor": "controlcenter",
            "content": sampleDrawerComp,
            "props": {
                "tag": id
            },
            "interactive": interactive,
            "keyboard": false,
            "dismissOnOutsideClick": false,
            "transient": true
        };
    }

    Component {
        id: transientComp

        TransientSurface {}
    }

    // A bar and the surface of its transient panels, as a host makes them.
    function makePair() {
        const host = makeHost().host;
        host.width = 1280;
        host.height = 720;
        const surface = createTemporaryObject(transientComp, testCase, {
            "bar": host
        });
        verify(surface, "TransientSurface instantiates");
        // ShellEngine gives a panel its size when it makes the layer surface.
        surface.width = 1280;
        surface.height = surface.thickness + surface.shadowSize;
        compare(host.transientSurface, surface);
        return {
            "host": host,
            "surface": surface
        };
    }

    function test_the_transient_surface_takes_nothing_from_the_desktop() {
        const {
            host,
            surface
        } = makePair();
        compare(surface.panelLayer, PanelWindow.LayerOverlay);
        verify(!surface.exclusiveZoneEnabled);
        compare(surface.exclusiveZone, -1);
        compare(surface.keyboardFocus, PanelWindow.None);
        verify(!surface.mapped, "it has no layer surface while it shows nothing");

        host.covered = true;
        host.drawerSpec = transientPanel("toast", true);
        verify(surface.mapped);
        compare(surface.keyboardFocus, PanelWindow.None);
        compare(host.keyboardFocus, PanelWindow.None);
        tryVerify(() => host._bodyHeight > 100);
        host.drawerSpec = null;
        verify(surface.mapped, "it stays while the panel closes");
        tryVerify(() => !surface.mapped, 3000);

        host.drawerSpec = drawer();
        verify(!surface.mapped, "a drawer of the user is not on this surface");
        host.drawerSpec = null;
        host.covered = false;
        host.drawerSpec = transientPanel("toast", true);
        verify(!surface.mapped, "the bar shows the panel while the band is on screen");
    }

    function test_the_input_region_is_the_card_of_a_toast() {
        const {
            host,
            surface
        } = makePair();
        host.covered = true;
        compare(surface.inputRegion.length, 0);

        host.drawerSpec = transientPanel("osd", false);
        compare(surface.inputRegion.length, 0, "an OSD lets the pointer through");
        compare(host.inputRegion.length, 1);
        compare(host.inputRegion[0], host.bandRect);

        host.drawerSpec = transientPanel("toast", true);
        compare(surface.inputRegion.length, 1);
        compare(surface.inputRegion[0], Qt.rect(host.drawerRect.x, Appearance.barOffset, 260, 180));
        compare(host.inputRegion.length, 1, "the bar takes the pointer only on the band");
        compare(host.inputRegion[0], host.bandRect);

        host.drawerSpec = null;
        compare(surface.inputRegion.length, 0, "a closing toast lets the pointer through");

        host.covered = false;
        host.drawerSpec = transientPanel("toast", true);
        compare(surface.inputRegion.length, 0);
        compare(host.inputRegion.length, 2, "the bar takes the pointer on the band and the card");
    }

    // One surface draws the band, the glass and the content of a panel, so they
    // always move together.
    function test_the_bar_shows_a_panel_while_the_band_is_on_screen() {
        const {
            host,
            surface
        } = makePair();
        const body = findChild(host, "shellBody");
        host.drawerSpec = transientPanel("osd", false);
        verify(body.open);
        compare(host._mountedDrawerItem.tag, "osd");
        verify(host._mountedDrawerItem.parent !== surface.contentHost);
        tryCompare(body, "drawerHeight", 180);
        verify(host.mapBlurRect.height > 0);
        compare(surface.bodyHeight, 0);
        compare(surface.glassRect.height, 0);
        host.drawerSpec = null;
        verify(host._mountedDrawerItem, "the content stays while the drawer closes");
        tryVerify(() => host._mountedDrawerItem === null, 3000);
    }

    // The host can move the panel past a band that it leaves in view.
    function test_the_edge_offset_moves_the_panel() {
        const {
            host,
            surface
        } = makePair();
        surface.edgeOffset = 90;
        host.covered = true;
        host.drawerSpec = transientPanel("toast", true);
        compare(surface.inputRegion[0].y, 90);
        tryVerify(() => surface.glassRect.height === 180);
        compare(surface.glassRect.y, 90);
    }

    // With the band covered there is nothing to join: the surface draws a
    // complete shape, and the bar does not change.
    function test_a_covered_band_leaves_the_whole_panel_to_the_surface() {
        const {
            host,
            surface
        } = makePair();
        const body = findChild(host, "shellBody");
        host.covered = true;
        host.drawerSpec = transientPanel("osd", false);
        verify(!body.open);
        compare(host.mapBlurRect.height, 0);
        tryCompare(surface, "bodyHeight", 180);
        compare(body.drawerHeight, 0);
        tryVerify(() => surface.glassRect.width === 260);
        compare(surface.glassRect.y, Appearance.barOffset);
        compare(surface.glassRect.x, host.drawerRect.x);
        const view = surface.contentHost.parent;
        fuzzyCompare(view.y, Appearance.barOffset, 0.01);
        fuzzyCompare(view.height, 180, 0.5);

        host.drawerSpec = null;
        verify(host._mountedDrawerItem, "the content stays while the shape closes");
        verify(surface.contentHost.parent.height > 100, "the content stays in the shape that closes");
        tryVerify(() => host._mountedDrawerItem === null && !surface.mapped, 3000);
        compare(body.drawerHeight, 0);
    }

    // A window can go fullscreen, or leave, while a panel shows.
    function test_the_glass_changes_hands_when_the_band_is_covered() {
        const {
            host,
            surface
        } = makePair();
        const body = findChild(host, "shellBody");
        host.drawerSpec = transientPanel("toast", true);
        tryCompare(body, "drawerHeight", 180);
        const item = host._mountedDrawerItem;
        host.covered = true;
        verify(!body.open);
        tryCompare(surface, "bodyHeight", 180);
        compare(host._mountedDrawerItem, item, "the content stays the same item");
        compare(item.parent, surface.contentHost);
        host.covered = false;
        verify(body.open);
        verify(item.parent !== surface.contentHost);
        compare(surface.bodyHeight, 0, "no empty shape closes over the band");
        verify(!surface.mapped);
        tryCompare(body, "drawerHeight", 180);
        compare(surface.bodyHeight, 0);
        compare(host._mountedDrawerItem, item);
    }

    function cleanup() {
        AppearanceStore.setValue("edge", "top");
    }

    function test_a_bar_at_the_bottom_edge() {
        AppearanceStore.setValue("edge", "bottom");
        const {
            host,
            surface
        } = makePair();
        compare(surface.edge, PanelWindow.Bottom);
        host.covered = true;
        host.drawerSpec = transientPanel("toast", true);
        compare(surface.inputRegion[0].y + 180, surface.height - Appearance.barOffset);
        tryVerify(() => surface.glassRect.height === 180);
        compare(surface.glassRect.y + 180, surface.height - Appearance.barOffset);
    }
}
