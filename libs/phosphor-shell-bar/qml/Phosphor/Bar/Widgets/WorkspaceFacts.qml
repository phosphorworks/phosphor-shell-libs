// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Shell

// What the bar knows about each workspace: its number, the name that the user
// gave it, its layout mode, whether it has windows and whether one of them
// needs attention.
//
// The list of the workspaces comes from the ext-workspace protocol, which has
// no windows and no modes. A compositor with a live controller gives these. For
// other compositors, they come from the placement map of each workspace.
QtObject {
    id: root

    property string screenName: ""
    // Injected by the shell host. Duck-typed: `connected`, `workspaces` and
    // `windows`, where `workspace` of a window is the number of its workspace.
    property QtObject live: typeof CompositorLive !== "undefined" ? CompositorLive : null
    property var entries: Workspaces.entries
    // The placement map of the workspace at an index.
    property var mapFor: index => screenName !== "" ? PlacementMap.forScreenDesktop(screenName, index) : null

    // The controller tells the end of a move or a resize in a signal of its own.
    property int _framesRevision: 0
    readonly property Connections _frames: Connections {
        target: root.live
        ignoreUnknownSignals: true

        function onWindowFramesSettled() {
            root._framesRevision += 1;
        }
    }

    readonly property bool _connected: live !== null && live.connected === true
    readonly property var _liveWorkspaces: _connected ? Array.from(live.workspaces || []) : []
    readonly property var _liveWindows: {
        void root._framesRevision;
        return _connected ? Array.from(live.windows || []) : [];
    }

    readonly property int count: entries.length
    readonly property int current: entries.findIndex(entry => entry.active)
    readonly property var rows: Array.from(entries).map((entry, index) => root._row(entry, index))
    readonly property var occupied: root._indexes(row => row.occupied)
    readonly property var urgent: root._indexes(row => row.urgent)
    readonly property var labels: rows.map(row => row.label)

    function _indexes(test: var): var {
        const out = [];
        rows.forEach((row, index) => {
            if (test(row))
                out.push(index);
        });
        return out;
    }

    function _row(entry: var, index: int): var {
        const row = {
            "number": index + 1,
            "name": entry.name,
            "kind": "",
            "mode": "",
            "occupied": false,
            "urgent": entry.urgent,
            // The windows of the live controller. The placement map does not
            // have all floating windows, and these are all of them.
            "windows": []
        };
        if (_connected) {
            const details = _liveWorkspaces[index];
            const windows = _liveWindows.filter(window => window.workspace === (details?.number ?? row.number));
            row.kind = kindOf(details?.layoutMode ?? "");
            // The default mode of the compositor is the one that the placement
            // service has for this workspace, if it has one.
            if (row.kind === "floating") {
                const map = mapFor(index);
                row.kind = kindOf(map ? map.mode : -1) || row.kind;
            }
            row.windows = windows;
            row.occupied = windows.length > 0;
            row.urgent = row.urgent || windows.some(window => window.urgent === true);
        } else if (screenName !== "") {
            // The map of the current workspace is the live one.
            void Workspaces.activeIndex;
            const map = mapFor(index);
            row.kind = kindOf(map ? map.mode : -1);
            row.occupied = map ? map.occupied : false;
            row.urgent = row.urgent || (map ? map.urgent : false);
        }
        row.mode = modeName(row.kind);
        row.label = [qsTr("Workspace %1").arg(row.number), row.name, row.mode].filter(part => part !== "").join(", ");
        return row;
    }

    // A mode comes as the word of the compositor or as the number of the
    // placement map. The default mode has no layout, and its windows float.
    function kindOf(mode: var): string {
        switch (typeof mode === "string" ? mode.toLowerCase() : mode) {
        case 0:
        case "snap":
        case "snapping":
        case "zones":
            return "snapping";
        case 1:
        case "autotile":
        case "tile":
        case "tiling":
            return "tiling";
        case 2:
        case "scroll":
        case "scrolling":
            return "scrolling";
        case "luau":
        case "custom":
            return "custom";
        case "off":
            return "off";
        case "default":
        case "float":
        case "floating":
            return "floating";
        default:
            return "";
        }
    }

    // The name of a layout mode for the user, or an empty text.
    function modeName(mode: var): string {
        const names = {
            "snapping": qsTr("Snapping"),
            "tiling": qsTr("Tiling"),
            "scrolling": qsTr("Scrolling"),
            "custom": qsTr("Custom layout"),
            "floating": qsTr("Floating"),
            "off": qsTr("Placement off")
        };
        return names[kindOf(mode)] ?? "";
    }

    function modeIcon(mode: var): string {
        const icons = {
            "snapping": "zones",
            "scrolling": "scrolling",
            "floating": "float",
            "off": "window"
        };
        return icons[kindOf(mode)] ?? "tiling";
    }
}
