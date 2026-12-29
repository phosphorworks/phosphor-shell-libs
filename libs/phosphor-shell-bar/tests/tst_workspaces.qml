// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar

Item {
    id: root

    width: 700
    height: 200

    // A live compositor controller, as the shell host gives it.
    Component {
        id: liveComp

        QtObject {
            property bool connected: true
            property string activeLayoutMode: "scroll"
            property var activeTags: []
            property int tabGroupCount: 0
            property int portalCount: 0
            property var workspaces: []
            property var windows: []
        }
    }
    Component {
        id: factsComp

        WorkspaceFacts {}
    }
    Component {
        id: buttonsComp

        WorkspaceButtons {}
    }
    Component {
        id: statusComp

        CompositorStatus {}
    }
    SignalSpy {
        id: pickedSpy

        signalName: "picked"
    }

    TestCase {
        name: "BarWorkspaces"
        when: windowShown

        function entries(count, current, names) {
            return Array.from({
                "length": count
            }, (_, index) => ({
                        "id": "w" + index,
                        "name": (names ?? {})[index] ?? "",
                        "active": index === current,
                        "urgent": false
                    }));
        }
        function buttons(count, current, properties) {
            const item = createTemporaryObject(buttonsComp, root, properties ?? {});
            // Children of the item, so that they live as long as its bindings.
            const live = liveComp.createObject(item, {
                "workspaces": Array.from({
                    "length": count
                }, (_, index) => ({
                            "number": index + 1,
                            "layoutMode": "default"
                        }))
            });
            item.facts = factsComp.createObject(item, {
                "live": live,
                "entries": entries(count, current)
            });
            verify(item);
            item.width = Qt.binding(() => item.implicitWidth);
            item.height = Qt.binding(() => item.implicitHeight);
            pickedSpy.target = item;
            pickedSpy.clear();
            return item;
        }

        function test_aRowTellsTheNumberTheNameAndTheMode() {
            const live = createTemporaryObject(liveComp, root, {
                "workspaces": [
                    {
                        "number": 1,
                        "name": "Workspace 1",
                        "layoutMode": "autotile"
                    },
                    {
                        "number": 2,
                        "name": "",
                        "layoutMode": "scroll"
                    },
                    {
                        "number": 3,
                        "layoutMode": "default"
                    }
                ],
                "windows": [
                    {
                        "workspace": 2,
                        "floating": true
                    }
                ]
            });
            const facts = createTemporaryObject(factsComp, root, {
                "live": live,
                "entries": entries(3, 0, {
                    0: "Mail"
                })
            });
            compare(facts.labels, ["Workspace 1, Mail, Tiling", "Workspace 2, Scrolling", "Workspace 3, Floating"]);
            compare(facts.current, 0);
            compare(facts.occupied, [1], "a floating window fills its workspace too");
            compare(facts.urgent, []);
            live.windows = [
                {
                    "workspace": 3,
                    "urgent": true
                }
            ];
            compare(facts.occupied, [2]);
            compare(facts.urgent, [2]);
        }

        // The dots and the map tell the same mode: the default mode of the
        // compositor is the mode that the placement service has.
        function test_theDefaultModeIsTheModeOfTheMap() {
            const live = createTemporaryObject(liveComp, root, {
                "workspaces": [
                    {
                        "number": 1,
                        "layoutMode": "default"
                    },
                    {
                        "number": 2,
                        "layoutMode": "default"
                    }
                ]
            });
            const facts = createTemporaryObject(factsComp, root, {
                "live": live,
                "mapFor": index => ({
                            "mode": index === 0 ? 0 : -1
                        }),
                "entries": entries(2, 0)
            });
            compare(facts.labels, ["Workspace 1, Snapping", "Workspace 2, Floating"]);
        }

        // With no live controller, the protocol can still ask for attention.
        function test_withoutAControllerTheProtocolTells() {
            const list = entries(2, 0);
            list[1].urgent = true;
            const facts = createTemporaryObject(factsComp, root, {
                "live": null,
                "entries": list
            });
            compare(facts.urgent, [1]);
            compare(facts.labels, ["Workspace 1", "Workspace 2"]);
        }

        // BAR-14: a bar with little room shows the workspaces around the current
        // one, and no dot is cut.
        function test_aNarrowStripShowsTheCurrentWorkspace_data() {
            return [
                {
                    "tag": "all fit",
                    "count": 6,
                    "current": 2,
                    "room": 600,
                    "shown": 6,
                    "first": 0
                },
                {
                    "tag": "at the start",
                    "count": 12,
                    "current": 0,
                    "room": 150,
                    "shown": 5,
                    "first": 0
                },
                {
                    "tag": "in the middle",
                    "count": 12,
                    "current": 6,
                    "room": 150,
                    "shown": 5,
                    "first": 4
                },
                {
                    "tag": "at the end",
                    "count": 12,
                    "current": 11,
                    "room": 150,
                    "shown": 5,
                    "first": 7
                },
                {
                    "tag": "no room",
                    "count": 12,
                    "current": 8,
                    "room": 0,
                    "shown": 1,
                    "first": 8
                },
                {
                    "tag": "one workspace",
                    "count": 1,
                    "current": 0,
                    "room": 600,
                    "shown": 1,
                    "first": 0
                }
            ];
        }
        function test_aNarrowStripShowsTheCurrentWorkspace(row) {
            const item = buttons(row.count, row.current, {
                "maximumWidth": row.room
            });
            const strip = findChild(item, "workspaceStrip");
            compare(strip.count, row.shown);
            compare(strip.first, row.first);
            verify(item.implicitWidth <= Math.max(row.room, item.minimumWidth));
            verify(strip.itemAt(row.current) !== null, "the current workspace shows");
        }

        function test_aClickAndTheWheelChangeTheWorkspace() {
            const item = buttons(4, 1);
            verify(waitForRendering(item));
            const strip = findChild(item, "workspaceStrip");
            mouseClick(strip.itemAt(3));
            compare(pickedSpy.count, 1);
            compare(pickedSpy.signalArguments[0][0], 3);
            pickedSpy.clear();
            mouseWheel(item, 10, 10, 0, -120);
            compare(pickedSpy.count, 1);
            compare(pickedSpy.signalArguments[0][0], 2);
            mouseWheel(item, 10, 10, 0, 120);
            compare(pickedSpy.count, 2);
            compare(pickedSpy.signalArguments[1][0], 0);
            // Small steps of a touchpad add up to one workspace.
            pickedSpy.clear();
            for (let step = 0; step < 5; ++step)
                mouseWheel(item, 10, 10, 0, -30);
            compare(pickedSpy.count, 1);
            // No workspace is after the last one.
            pickedSpy.clear();
            item.facts.entries = entries(4, 3);
            mouseWheel(item, 10, 10, 0, -240);
            compare(pickedSpy.count, 0);
        }

        // The tooltip keeps its dot and its text while it fades away.
        function test_theTooltipFollowsTheDots() {
            const item = buttons(4, 1);
            verify(waitForRendering(item));
            const strip = findChild(item, "workspaceStrip");
            mouseMove(root, root.width - 1, root.height - 1);
            for (const index of [2, 3]) {
                mouseMove(strip.itemAt(index));
                tryCompare(strip, "hovered", index);
                compare(item._tipDot, strip.itemAt(index));
            }
            mouseMove(root, root.width - 1, root.height - 1);
            tryCompare(strip, "hovered", -1);
            compare(item._tipDot, strip.itemAt(3));
        }

        // BAR-24: the chip printed autotile and scroll, the words of the compositor.
        function test_theCompositorChipUsesTheNamesOfTheModes_data() {
            return [
                {
                    "tag": "autotile",
                    "name": "Tiling"
                },
                {
                    "tag": "scroll",
                    "name": "Scrolling"
                },
                {
                    "tag": "snap",
                    "name": "Snapping"
                },
                {
                    "tag": "luau",
                    "name": "Custom layout"
                },
                {
                    "tag": "default",
                    "name": "Floating"
                }
            ];
        }
        function test_theCompositorChipUsesTheNamesOfTheModes(row) {
            const live = createTemporaryObject(liveComp, root, {
                "activeLayoutMode": row.tag,
                "activeTags": ["web"]
            });
            const item = createTemporaryObject(statusComp, root, {
                "liveController": live
            });
            const chip = findChild(item, "compositorChip");
            compare(item.details, row.name + ", web");
            verify(chip.Accessible.name.includes(row.name));
            compare(findChild(item, "compositorTag").text, "#web");
        }

        // The layout chip shows the mode, so a mode alone needs no second chip.
        function test_theCompositorChipShowsOnlyWhatIsThere() {
            const live = createTemporaryObject(liveComp, root, {});
            const item = createTemporaryObject(statusComp, root, {
                "liveController": live
            });
            verify(!item.visible);
            compare(item.implicitWidth, 0);
            live.tabGroupCount = 2;
            verify(item.visible);
            tryVerify(() => item.implicitWidth > 0);
            compare(findChild(item, "compositorTabGroups").text, "2");
            verify(!findChild(item, "compositorPortals").visible);
            live.portalCount = 1;
            verify(findChild(item, "compositorPortals").visible);
            live.activeTags = ["code", "review"];
            compare(findChild(item, "compositorTag").text, "#code");
            item.narrow = true;
            compare(findChild(item, "compositorTag").text, "2");
        }

        function test_customModeIdsResolveDescriptorAndFallbackNamesAndIcons() {
            const customMap = {
                "mode": -1,
                "modeId": "monocle",
                "availableModes": [
                    {
                        "id": "monocle",
                        "name": "Monocle Stack",
                        "icon": "view-fullscreen"
                    }
                ],
                "modeDescriptorFor": id => id === "monocle" ? ({
                            "id": "monocle",
                            "name": "Monocle Stack",
                            "icon": "view-fullscreen"
                        }) : ({})
            };
            const facts = createTemporaryObject(factsComp, root, {
                "live": null,
                "screenName": "DP-1",
                "mapFor": () => customMap,
                "entries": entries(1, 0)
            });
            compare(facts.kindOf("monocle"), "monocle");
            compare(facts.kindOf("tiling"), "autotile");
            compare(facts.kindOf("autotile"), "autotile");
            compare(facts.kindOf(1), "autotile");
            compare(facts.modeName("monocle", customMap), "Monocle Stack");
            compare(facts.modeIcon("monocle", customMap), "fullscreen");
            // Without a descriptor, unknown valid mode IDs humanize cleanly and use a Design icon fallback.
            compare(facts.modeName("paper-stack"), "Paper stack");
            compare(facts.modeIcon("paper-stack"), "grid");
            compare(facts.labels, ["Workspace 1, Monocle Stack"]);
        }
    }
}
