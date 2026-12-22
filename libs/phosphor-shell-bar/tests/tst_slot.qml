// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Behavior tests for Slot: it mounts every widget id across its groups
// through the injected registry, skips an unresolvable id (the registry
// returned null), and mounts nothing when no registry is provided or the
// group list is empty. The chip cases cover the grouping contract: each
// group renders its own chip, a chip whose widgets all hide themselves
// collapses to nothing, and a chip with one hidden widget among visible
// ones survives. A fake registry stands in for the C++ BarController so
// the slot's mounting logic is exercised without the shell process or
// real services.

import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Design as Design
import Phosphor.Theme

TestCase {
    id: testCase

    name: "Slot"

    // Trivial bar-widget stand-in with a known implicit size.
    Component {
        id: fakeWidget

        Item {
            implicitWidth: 30
            implicitHeight: 20
        }
    }

    // A widget that hides itself (zero implicit width), like Battery on a
    // desktop or the inert FocusedApp. Its cell collapses.
    Component {
        id: zeroWidget

        Item {
            implicitWidth: 0
            implicitHeight: 20
        }
    }

    // Registry-free provider: counts creations and records ids so the
    // mounting contract is observable. failFor simulates an unregistered
    // id (the real BarController returns null for those); zeroFor simulates
    // a widget that mounts but hides itself.
    QtObject {
        id: fakeRegistry

        property int created: 0
        property var mountedIds: []
        property string failFor: ""
        property string zeroFor: ""

        function createWidgetFor(id, parent) {
            if (id === fakeRegistry.failFor)
                return null;
            fakeRegistry.created++;
            fakeRegistry.mountedIds = fakeRegistry.mountedIds.concat([id]);
            if (id === fakeRegistry.zeroFor)
                return zeroWidget.createObject(parent, {});
            return fakeWidget.createObject(parent, {});
        }
    }

    // The chip delegates are children of the Slot RowLayout (a Repeater
    // reparents its delegates to the Repeater's parent). Chips carry a
    // `hasContent` property; the Repeater itself does not.
    function chips(slot) {
        let result = [];
        for (let i = 0; i < slot.children.length; i++) {
            const c = slot.children[i];
            if (c && c.hasContent !== undefined)
                result.push(c);
        }
        return result;
    }

    // Count chips that occupy layout space, rather than ones that merely
    // report hasContent. Asserting hasContent alone would keep passing if
    // the zero-width arm of implicitWidth were deleted and empty pills
    // started taking up room in the bar.
    //
    // Item.visible is deliberately NOT part of this: it is EFFECTIVE
    // visibility, so every chip reads false while the slot hangs off an
    // offscreen TestCase with no visible ancestor chain, regardless of its
    // own binding. Width is the observable that actually drives collapse.
    function renderedChipCount(slot) {
        let n = 0;
        const c = chips(slot);
        for (let i = 0; i < c.length; i++)
            if (c[i].implicitWidth > 0)
                n++;
        return n;
    }

    // The chip for a group, by index, so a test can assert its geometry.
    function chipAt(slot, index) {
        return chips(slot)[index];
    }

    Component {
        id: slotComp

        Slot {
            registry: fakeRegistry
        }
    }

    // A QObject carrying no createWidgetFor, for the mis-injection case.
    Component {
        id: bareObject

        QtObject {}
    }

    function init() {
        fakeRegistry.created = 0;
        fakeRegistry.mountedIds = [];
        fakeRegistry.failFor = "";
        fakeRegistry.zeroFor = "";
    }

    function test_mounts_every_id_across_groups() {
        createTemporaryObject(slotComp, testCase, {
            "groups": [["clock", "battery"], ["tray"]]
        });
        compare(fakeRegistry.created, 3, "every id across all groups is mounted");
        compare(fakeRegistry.mountedIds, ["clock", "battery", "tray"], "ids mounted in order");
    }

    function test_unresolvable_id_is_skipped() {
        fakeRegistry.failFor = "missing";
        createTemporaryObject(slotComp, testCase, {
            "groups": [["clock", "missing", "battery"]]
        });
        compare(fakeRegistry.created, 2, "only the resolvable ids mount");
        compare(fakeRegistry.mountedIds, ["clock", "battery"], "the unresolvable id is skipped");
    }

    function test_no_registry_mounts_nothing() {
        createTemporaryObject(slotComp, testCase, {
            "registry": null,
            "groups": [["clock"]]
        });
        compare(fakeRegistry.created, 0, "nothing mounts without a registry");
    }

    function test_empty_groups_mount_nothing() {
        createTemporaryObject(slotComp, testCase, {
            "groups": []
        });
        compare(fakeRegistry.created, 0, "an empty group list mounts nothing");
    }

    function test_each_group_is_its_own_chip() {
        const s = createTemporaryObject(slotComp, testCase, {
            "groups": [["clock"], ["audio", "network"], ["power"]]
        });
        // tryVerify re-invokes the closure each poll, so it observes the
        // layout settling; a bound property would cache its first result.
        tryVerify(() => renderedChipCount(s) === 3, 3000, "three groups render three chips");
        compare(fakeRegistry.created, 4, "every id across the three groups mounted");
        // The chip must paint the theme token, not a default.
        //
        // This is a regression guard, not decoration: listing a module under
        // qt_add_qml_module IMPORTS (rather than DEPENDENCIES) injects its
        // unqualified type names into every file here, which can shadow the
        // Phosphor.Theme singleton across the bar and make every color read
        // undefined.
        // Groups paint no background any more; the hairline between groups
        // is the one themed color, and it must read the Phosphor token.
        compare(chipAt(s, 1).children[0].color, Appearance.text, "the hairline paints the theme token, so Theme is not shadowed");
    }

    function test_chip_collapses_when_every_widget_hides() {
        // A chip whose widgets all report zero width (Battery on a desktop,
        // the inert FocusedApp) must collapse so no empty pill shows.
        fakeRegistry.zeroFor = "battery";
        const s = createTemporaryObject(slotComp, testCase, {
            "groups": [["clock"], ["battery"]]
        });
        tryVerify(() => renderedChipCount(s) === 1, 3000, "the all-hidden chip collapses, the other stays");
        compare(fakeRegistry.created, 2, "both widgets were still mounted");
        // Assert the collapsed chip directly, so deleting the zero-width
        // arm or breaking the predicate fails this test rather than only
        // shifting a count.
        const collapsed = chipAt(s, 1);
        compare(collapsed.hasContent, false, "the all-hidden chip reports no content");
        compare(collapsed.implicitWidth, 0, "the collapsed chip reserves no width");
        // And the slot must not keep a spacing slot for it. QQuickLayout
        // honors EXPLICIT visible (unlike Item.visible's effective value),
        // so a broken `visible:` binding leaves a phantom gap that shows up
        // here as extra width even though the chip itself is zero-wide.
        // tryCompare, not compare: the parent RowLayout's own implicitWidth
        // settles on a later polish pass than the child chip's, so a plain
        // compare here races the layout.
        tryCompare(s, "implicitWidth", chipAt(s, 0).implicitWidth, 3000, "the collapsed chip leaves no spacing slot behind");
    }

    function test_chip_survives_a_partially_hidden_group() {
        // One hidden widget in a group must not collapse the whole chip.
        fakeRegistry.zeroFor = "battery";
        const s = createTemporaryObject(slotComp, testCase, {
            "groups": [["battery", "clock"]]
        });
        tryVerify(() => renderedChipCount(s) === 1, 3000, "the chip stays for its remaining visible widget");
        compare(fakeRegistry.created, 2, "both widgets were mounted");
        // The hidden cell must not leave a spacing slot inside the chip
        // either: the chip should be exactly the visible widget plus its
        // own padding.
        // tryCompare for the same reason: the preceding tryVerify is already
        // satisfied while the hidden cell still holds its spacing slot.
        tryCompare(chipAt(s, 0), "implicitWidth", 30, 3000, "the hidden cell leaves no spacing slot inside the chip");
    }

    function test_unusable_group_entries_are_ignored() {
        // Neither a list nor a string: the entry is dropped with a warning
        // rather than mounting anything or throwing.
        const s = createTemporaryObject(slotComp, testCase, {
            "groups": [null, 5, ["clock"]]
        });
        compare(fakeRegistry.created, 1, "only the usable group mounts");
        tryVerify(() => renderedChipCount(s) === 1, 3000, "the unusable entries render no chip");
    }

    function test_registry_without_the_method_mounts_nothing() {
        // The property is typed QtObject, so any QObject assigns cleanly;
        // a mis-injected object lacking createWidgetFor must be refused by
        // the duck-type guard rather than throwing.
        const bare = createTemporaryObject(bareObject, testCase, {});
        createTemporaryObject(slotComp, testCase, {
            "registry": bare,
            "groups": [["clock"]]
        });
        compare(fakeRegistry.created, 0, "nothing mounts through a registry with no createWidgetFor");
    }

    function test_bare_string_group_is_normalised() {
        // A layout editor writing ["clock"] instead of [["clock"]] must get
        // a one-widget chip, not a Repeater walking the string's characters.
        const s = createTemporaryObject(slotComp, testCase, {
            "groups": ["clock"]
        });
        compare(fakeRegistry.created, 1, "the bare string mounts exactly one widget");
        compare(fakeRegistry.mountedIds, ["clock"], "and it is the id itself, not a character");
    }
    Component {
        id: regionComp
        BarRegion {
            registry: fakeRegistry
            maximumWidth: 100
        }
    }
    function test_overflowStaysBoundedAndRetainsEveryWidget() {
        const region = createTemporaryObject(regionComp, testCase, {
            groups: [["a", "b", "c", "d", "e", "f"]]
        });
        verify(region !== null);
        tryCompare(region, "mountedCount", 6);
        tryCompare(region, "overflowing", true);
        verify(region.width <= 100);
        verify(region.cellFor("f") !== null);
        region.maximumWidth = 600;
        tryCompare(region, "overflowing", false);
        compare(region.mountedCount, 6);
        verify(region.width < 600);
    }

    Component {
        id: partsComp

        BarParts {}
    }

    // The center is in the middle, and it moves before the left region is cut.
    function test_theCenterMovesForTheLeftRegion_data() {
        return [
            {
                "tag": "all fit",
                "width": 1000,
                "need": 300,
                "leftRoom": 455,
                "centerX": 475,
                "rightRoom": 455
            },
            {
                "tag": "the center moves",
                "width": 600,
                "need": 300,
                "leftRoom": 300,
                "centerX": 320,
                "rightRoom": 210
            },
            {
                "tag": "the right region keeps its widgets",
                "width": 600,
                "need": 450,
                "leftRoom": 410,
                "centerX": 430,
                "rightRoom": 100
            },
            {
                "tag": "no room",
                "width": 60,
                "need": 450,
                "leftRoom": 0,
                "centerX": 20,
                "rightRoom": 0
            }
        ];
    }
    function test_theCenterMovesForTheLeftRegion(row) {
        const parts = createTemporaryObject(partsComp, testCase, {
            "width": row.width,
            "leftNeed": row.need,
            "centerWidth": 50,
            "rightKept": 100
        });
        compare(parts.leftRoom, row.leftRoom);
        parts.leftWidth = Math.min(row.need, parts.leftRoom);
        compare(parts.centerX, row.centerX);
        compare(parts.rightRoom, row.rightRoom);
        compare(parts.leftRoom, row.leftRoom, "the width of the region does not change its own room");
    }

    // A bar with a width that is not even: the center is on a whole pixel.
    function test_theCenterIsOnAWholePixel() {
        const parts = createTemporaryObject(partsComp, testCase, {
            "width": 1000,
            "centerWidth": 57
        });
        compare(parts.centerX, 472);
        parts.leftWidth = 500.4;
        compare(parts.centerX, 521);
        // The widgets that always stay do not lose a part of a pixel.
        parts.leftNeed = 2000;
        parts.rightKept = 100.6;
        parts.leftWidth = parts.leftRoom;
        verify(parts.rightRoom >= parts.rightKept, parts.rightRoom);
    }

    Component {
        id: dotsWidget

        Item {
            property real maximumWidth: 10000
            readonly property real minimumWidth: 28
            readonly property real neededWidth: 140

            implicitWidth: Math.max(minimumWidth, Math.min(neededWidth, maximumWidth))
            implicitHeight: 20
        }
    }
    QtObject {
        id: dotsRegistry

        function createWidgetFor(id, parent) {
            return (id === "dots" ? dotsWidget : adaptiveWidget).createObject(parent, {});
        }
    }

    // A widget before the dots shrinks first, while there is room for all the dots.
    function test_theDotsKeepTheirRoom() {
        const region = createTemporaryObject(regionComp, testCase, {
            registry: dotsRegistry,
            groups: [["adaptive1", "dots"]],
            maximumWidth: 200
        });
        tryCompare(region, "mountedCount", 2);
        compare(region.cellFor("dots").widget.implicitWidth, 140);
        compare(region.cellFor("adaptive1").widget.implicitWidth, 200 - 140 - Design.Metrics.space4);
        region.maximumWidth = 100;
        verify(region.cellFor("dots").widget.implicitWidth >= 28);
        verify(region.cellFor("dots").widget.implicitWidth < 140);
    }

    // The focused app goes away first, with no chip in its place.
    function test_aDroppedWidgetNeedsNoChip() {
        const region = createTemporaryObject(regionComp, testCase, {
            groups: [["a", "b", "app"]],
            dropIds: ["app"],
            maximumWidth: 3 * 30 + 2 * Design.Metrics.space4
        });
        tryCompare(region, "mountedCount", 3);
        compare(region.hiddenIds, []);
        region.maximumWidth -= 1;
        compare(region.hiddenIds, ["app"]);
        compare(region.menuIds, []);
        verify(!region.overflowing);
        compare(region.cellFor("app").implicitWidth, 0);
        region.maximumWidth = 2 * 30 + Design.Metrics.space4 - 1;
        verify(region.overflowing);
        verify(!region.menuIds.includes("app"));
    }

    Component {
        id: raisedWidget

        Item {
            property bool raised: false

            implicitWidth: 20
            implicitHeight: 20
        }
    }
    QtObject {
        id: raisedRegistry

        function createWidgetFor(id, parent) {
            return raisedWidget.createObject(parent, {});
        }
    }

    // A widget knows when an open drawer brings its bar over a full screen window.
    function test_aWidgetKnowsThatItsBarIsRaised() {
        const region = createTemporaryObject(regionComp, testCase, {
            registry: raisedRegistry,
            groups: [["a"]]
        });
        tryCompare(region, "mountedCount", 1);
        const widget = region.cellFor("a").widget;
        verify(!widget.raised);
        region.raised = true;
        verify(widget.raised);
    }

    // Without the dropped app, the dots have their room again.
    function test_aDroppedWidgetGivesItsRoomToTheDots() {
        const gap = Design.Metrics.space4;
        const region = createTemporaryObject(regionComp, testCase, {
            registry: dotsRegistry,
            groups: [["adaptive1", "dots", "app"]],
            dropIds: ["app"],
            maximumWidth: 20 + 140 + 20 + 2 * gap
        });
        tryCompare(region, "mountedCount", 3);
        compare(region.hiddenIds, []);
        region.maximumWidth = 20 + 140 + gap + 6;
        compare(region.hiddenIds, ["app"]);
        compare(region.cellFor("dots").widget.implicitWidth, 140);
        compare(region.cellFor("adaptive1").widget.implicitWidth, 26);
    }

    // The widgets of `keepIds` go behind the chip after the others.
    function test_theKeptWidgetsFoldLast() {
        const region = createTemporaryObject(regionComp, testCase, {
            groups: [["a", "keep", "b", "last"]],
            keepIds: ["keep", "last"],
            collapseFromStart: true,
            maximumWidth: 1000
        });
        tryCompare(region, "mountedCount", 4);
        const chip = region.moreChip.implicitWidth + Design.Metrics.space4;
        compare(region.neededWidth, 4 * 30 + 3 * Design.Metrics.space4);
        compare(region.keptWidth, Math.min(region.neededWidth, 2 * 30 + Design.Metrics.space4 + chip));
        region.maximumWidth = 2 * 30 + Design.Metrics.space4 + chip;
        compare(region.hiddenIds, ["a", "b"]);
        region.maximumWidth = 30 + chip;
        compare(region.hiddenIds, ["a", "keep", "b"]);
        // The order of `keepIds` counts, not the order in the bar.
        region.keepIds = ["last", "keep"];
        compare(region.hiddenIds, ["a", "b", "last"]);
    }

    // BAR-14: a widget that does not fit goes behind the More chip as a whole.
    // The region cut it in half before, between two scroll arrows.
    function test_noWidgetIsCut_data() {
        return [
            {
                "tag": "the first widgets stay",
                "fromStart": false,
                "first": "a",
                "last": "f"
            },
            {
                "tag": "the last widgets stay",
                "fromStart": true,
                "first": "f",
                "last": "a"
            }
        ];
    }
    function test_noWidgetIsCut(row) {
        const region = createTemporaryObject(regionComp, testCase, {
            groups: [["a", "b", "c", "d", "e", "f"]],
            collapseFromStart: row.fromStart,
            maximumWidth: 160
        });
        tryCompare(region, "mountedCount", 6);
        tryVerify(() => region.hiddenIds.length > 0);
        verify(region.moreChip.width > 0);
        verify(region.hiddenIds.includes(row.last));
        verify(!region.hiddenIds.includes(row.first));
        // The layout sets its positions on the next polish.
        region.cellFor(row.first).parent.forceLayout?.();
        for (const id of ["a", "b", "c", "d", "e", "f"]) {
            const cell = region.cellFor(id);
            if (region.hiddenIds.includes(id))
                continue;
            const right = cell.mapToItem(region, cell.width, 0).x;
            verify(cell.width >= 30, id + " has its whole width");
            verify(right <= region.moreChip.x, id + " ends before the More chip");
        }
    }

    // Two widgets that can shrink get their room in order.
    Component {
        id: adaptiveWidget

        Item {
            property real maximumWidth: 10000
            property real minimumWidth: 20

            implicitWidth: Math.max(minimumWidth, Math.min(200, maximumWidth))
            implicitHeight: 20
        }
    }
    QtObject {
        id: adaptiveRegistry

        function createWidgetFor(id, parent) {
            return (id.startsWith("adaptive") ? adaptiveWidget : fakeWidget).createObject(parent, {});
        }
    }
    function test_adaptiveWidgetsShrinkBeforeOneIsHidden() {
        const region = createTemporaryObject(regionComp, testCase, {
            registry: adaptiveRegistry,
            groups: [["a", "adaptive1", "adaptive2"]],
            maximumWidth: 150
        });
        tryCompare(region, "mountedCount", 3);
        compare(region.hiddenIds, []);
        compare(region.cellFor("adaptive2").widget.implicitWidth, 20);
        verify(region.cellFor("adaptive1").widget.implicitWidth > 60);
        region.maximumWidth = 600;
        compare(region.cellFor("adaptive1").widget.implicitWidth, 200);
        compare(region.cellFor("adaptive2").widget.implicitWidth, 200);
    }

    // The room of a folded widget goes to the widgets that stay.
    function test_aFoldedWidgetGivesItsRoom() {
        const region = createTemporaryObject(regionComp, testCase, {
            registry: adaptiveRegistry,
            groups: [["adaptive1", "b", "c", "d", "e"]],
            maximumWidth: 150
        });
        tryCompare(region, "mountedCount", 5);
        verify(region.hiddenIds.length > 0);
        const shown = ["b", "c", "d", "e"].filter(id => !region.hiddenIds.includes(id));
        const others = shown.length * (30 + Design.Metrics.space4);
        const chip = region.moreChip.implicitWidth + Design.Metrics.space4;
        compare(region.cellFor("adaptive1").widget.implicitWidth, 150 - others - chip);
    }

    function test_aSpacerNeedsNoChip() {
        const region = createTemporaryObject(regionComp, testCase, {
            groups: [["a", "b", "spacer"]],
            maximumWidth: 2 * 30 + Design.Metrics.space4 + 45
        });
        tryCompare(region, "mountedCount", 3);
        region.maximumWidth = 2 * 30 + Design.Metrics.space4 + 10;
        verify(region.hiddenIds.includes("spacer"));
        compare(region.menuIds.includes("spacer"), false);
    }

    // The real strip: it draws an app and a button at least, so it does not
    // become narrower than these two.
    QtObject {
        id: threeApps

        property var items: ["one", "two", "three"].map(id => ({
                    "id": id,
                    "name": id,
                    "running": true,
                    "windows": 1
                }))
    }
    Component {
        id: stripWidget

        AppStripWidget {
            appsModel: threeApps
        }
    }
    QtObject {
        id: stripRegistry

        function createWidgetFor(id, parent) {
            return (id === "appstrip" ? stripWidget : fakeWidget).createObject(parent, {});
        }
    }
    function test_theAppStripFoldsAsAWhole_data() {
        return [
            {
                "tag": "some room",
                "left": 48
            },
            {
                "tag": "no room",
                "left": 0
            }
        ];
    }
    function test_theAppStripFoldsAsAWhole(row) {
        const region = createTemporaryObject(regionComp, testCase, {
            registry: stripRegistry,
            groups: [["a", "b", "appstrip"]],
            maximumWidth: 600
        });
        tryCompare(region, "mountedCount", 3);
        verify(region.cellFor("appstrip").widget.minimumWidth > row.left);
        compare(region.hiddenIds, []);
        region.maximumWidth = 2 * (30 + Design.Metrics.space4) + row.left;
        verify(region.hiddenIds.includes("appstrip"), String(region.hiddenIds));
        verify(region.overflowing);
    }
}
