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
import Phosphor.Shell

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

    function test_the_latch_is_empty_without_a_map() {
        const host = createTemporaryObject(hostComp, testCase);
        verify(host);
        host.paneOpen = true;
        compare(host._focusAtOpen, "", "no map means nothing to latch, not a crash");
    }

    // A drawer, an OSD or a toast shares the surface of the band. The surface
    // rests on the Top layer, and it rises to the Overlay layer while the body
    // shows, so that a fullscreen window does not cover the drawer.
    function test_the_bar_rises_while_its_body_shows() {
        const host = makeHost().host;
        host.width = 1280;
        host.height = 720;
        compare(host.panelLayer, PanelWindow.LayerTop);
        verify(!host.raised, "a closed bar rests on the Top layer");

        host.drawerInteractive = false;
        host.drawerKeyboard = false;
        host.drawerDismissOnOutsideClick = false;
        host.drawerId = "osd";
        host.drawerAnchor = "controlcenter";
        host.drawerContent = sampleDrawerComp;
        verify(host.raised, "an OSD with no keyboard raises the bar");

        host.drawerContent = null;
        host.drawerId = "";
        tryVerify(() => !host.raised, 3000, "the bar goes back to the Top layer once the body has closed");

        host._overflowOpen = true;
        verify(host.raised, "the overflow menu raises the bar");
        host._overflowOpen = false;
        tryVerify(() => !host.raised, 3000, "the bar goes back to the Top layer once the overflow menu has closed");
        host.mapPaneOpen = true;
        verify(host.raised, "the map pane raises the bar");
    }
}
