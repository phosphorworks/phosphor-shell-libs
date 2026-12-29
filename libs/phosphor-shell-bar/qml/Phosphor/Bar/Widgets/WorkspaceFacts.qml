// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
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
        let rowMap = null;
        if (_connected) {
            const details = _liveWorkspaces[index];
            const windows = _liveWindows.filter(window => window.workspace === (details?.number ?? row.number));
            row.kind = kindOf(details?.layoutMode ?? "");
            // The default mode of the compositor is the one that the placement
            // service has for this workspace, if it has one.
            if (row.kind === "floating") {
                rowMap = mapFor(index);
                row.kind = kindOf(modeOf(rowMap)) || row.kind;
            }
            row.windows = windows;
            row.occupied = windows.length > 0;
            row.urgent = row.urgent || windows.some(window => window.urgent === true);
        } else if (screenName !== "") {
            // The map of the current workspace is the live one.
            void Workspaces.activeIndex;
            rowMap = mapFor(index);
            row.kind = kindOf(modeOf(rowMap));
            row.occupied = rowMap ? rowMap.occupied : false;
            row.urgent = row.urgent || (rowMap ? rowMap.urgent : false);
        }
        row.mode = modeName(row.kind, rowMap);
        row.label = [qsTr("Workspace %1").arg(row.number), row.name, row.mode].filter(part => part !== "").join(", ");
        return row;
    }

    function _isHere(window: var): bool {
        return !window.output || screenName === "" || window.output === screenName;
    }

    // The minimized windows of a workspace. The placement map tells them only for a strip.
    function minimizedWindows(index: int): var {
        return (rows[index]?.windows ?? []).filter(window => window.minimized === true && _isHere(window)).map(window => ({
                    "windowId": String(window.stableId ?? ""),
                    "title": String(window.title ?? ""),
                    "appId": String(window.appId ?? ""),
                    "urgent": window.urgent === true,
                    "minimized": true
                }));
    }

    // The windows that no cell of a workspace has, as parts of the work area. A
    // tiling or a scrolling layout can have windows off the screen, so only its
    // windows that are marked as floating count. While no cell has a window yet,
    // all of them count. The order is the one of the workspace.
    function floatingWindows(index: int, map: var, screen: rect): var {
        const area = map?.workArea;
        const width = area && area.width > 0 ? area.width : screen.width;
        const height = area && area.height > 0 ? area.height : screen.height;
        const left = screen.x + (area ? area.x : 0);
        const top = screen.y + (area ? area.y : 0);
        // A zone can have more windows than the one that its cell names. An entry with no size is a
        // window in no zone.
        const cells = Array.from(map?.cells ?? []);
        const placed = (cells.length > 0 ? cells.concat(Array.from(map?.windows ?? []).filter(entry => entry.w > 0)) : []).map(entry => String(entry?.windowId ?? "")).filter(id => id !== "");
        const isPlaced = id => placed.some(cell => cell === id || cell.endsWith("|" + id));
        const mode = rows[index]?.kind || kindOf(modeOf(map));
        const strict = placed.length > 0 && mode !== "" && mode !== "snapping" && mode !== "floating" && mode !== "off";
        const out = [];
        for (const window of rows[index]?.windows ?? []) {
            if (window.minimized === true || !(window.frameWidth > 0) || !(window.frameHeight > 0) || !_isHere(window))
                continue;
            const id = String(window.stableId ?? "");
            if (strict && window.floating !== true || isPlaced(id))
                continue;
            const x = Math.max(0, (window.frameX - left) / width);
            const y = Math.max(0, (window.frameY - top) / height);
            const w = Math.min(1, (window.frameX + window.frameWidth - left) / width) - x;
            const h = Math.min(1, (window.frameY + window.frameHeight - top) / height) - y;
            if (w > 0 && h > 0)
                out.push({
                    "windowId": id,
                    "title": String(window.title ?? ""),
                    "appId": String(window.appId ?? ""),
                    "urgent": window.urgent === true,
                    "x": x,
                    "y": y,
                    "w": w,
                    "h": h,
                    "focused": window.focused === true,
                    "floating": true
                });
        }
        return out;
    }

    // Read canonical `modeId` from a PlacementMapScreen when present, falling back to legacy `mode` int.
    function modeOf(map: var): var {
        if (!map)
            return -1;
        if (typeof map.modeId === "string")
            return map.modeId;
        return map.mode;
    }

    function _descriptorOf(id: string, map: var): var {
        if (id === "")
            return null;
        void map?.availableModes;
        if (map && typeof map.modeDescriptorFor === "function") {
            const desc = map.modeDescriptorFor(id);
            if (desc && Object.keys(desc).length > 0)
                return desc;
        }
        if (typeof PlacementMap !== "undefined" && PlacementMap) {
            void PlacementMap.availableModes;
            if (typeof PlacementMap.modeDescriptor === "function") {
                const desc = PlacementMap.modeDescriptor(id);
                if (desc && Object.keys(desc).length > 0)
                    return desc;
            }
        }
        return null;
    }

    // A mode comes as the word of the compositor or as the canonical modeId / legacy number of the
    // placement map. The default mode has no layout, and its windows float.
    function kindOf(mode: var): string {
        if (typeof mode === "number") {
            if (mode === 0)
                return "snapping";
            if (mode === 1)
                return "autotile";
            if (mode === 2)
                return "scrolling";
            return "";
        }
        if (typeof mode !== "string")
            return "";
        const normalized = mode.trim().toLowerCase();
        switch (normalized) {
        case "":
        case "none":
            return "";
        case "snap":
        case "snapping":
        case "zones":
            return "snapping";
        case "autotile":
        case "tile":
        case "tiling":
            return "autotile";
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
            return /^[a-z0-9][a-z0-9-]*$/.test(normalized) ? normalized : "";
        }
    }

    // The name of a layout mode for the user, or an empty text.
    function modeName(mode: var, map = null): string {
        const id = kindOf(mode);
        if (id === "")
            return "";
        const desc = _descriptorOf(id, map);
        const descName = String(desc?.name ?? "").trim();
        if (descName !== "")
            return descName;
        const names = {
            "snapping": qsTr("Snapping"),
            "autotile": qsTr("Tiling"),
            "scrolling": qsTr("Scrolling"),
            "custom": qsTr("Custom layout"),
            "floating": qsTr("Floating"),
            "off": qsTr("Placement off")
        };
        if (Object.prototype.hasOwnProperty.call(names, id))
            return names[id];
        return id.charAt(0).toUpperCase() + id.slice(1).replace(/-/g, " ");
    }

    function modeIcon(mode: var, map = null): string {
        const id = kindOf(mode);
        const icons = {
            "snapping": "zones",
            "autotile": "tiling",
            "scrolling": "scrolling",
            "floating": "float",
            "off": "window"
        };
        const desc = _descriptorOf(id, map);
        const rawIcon = String(desc?.icon ?? "").trim();
        if (rawIcon !== "") {
            const mapped = {
                "view-grid-symbolic": "zones",
                "view-split-left-right": "tiling",
                "view-column": "scrolling",
                "view-fullscreen": "fullscreen"
            };
            if (Object.prototype.hasOwnProperty.call(mapped, rawIcon))
                return mapped[rawIcon];
            if (Design.Icons.has(rawIcon))
                return rawIcon;
        }
        return Object.prototype.hasOwnProperty.call(icons, id) ? icons[id] : (id !== "" && id !== "custom" ? "grid" : "tiling");
    }
}
