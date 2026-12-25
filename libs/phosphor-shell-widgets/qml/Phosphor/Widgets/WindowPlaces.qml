// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick

// The windows of a placement map: their names, their places in a picture of the screen, and where a drag
// puts them. It draws nothing. The window map of the bar and the overview show the same places with it.
//
// A place has its position in parts of the screen. A strip can start before 0 and end after 1: `extent`
// tells where. A drag asks `dropAt` for its target, and `drop` then moves the window.
QtObject {
    id: root

    // Duck-typed: a PlacementMapScreen.
    property var map: null
    // The windows that no layout places, with their positions on the screen, from 0 to 1. The map does
    // not know these positions, and in some modes it does not have the windows.
    property var floating: []
    // The minimized windows. The map marks them only in the scrolling mode, and it can miss them.
    property var minimized: []
    // The list of the apps, if the owner has one: `items` and `appById(id)`, which gives `desktopIcon`.
    property QtObject appsModel: null
    // The ids of the windows in front of the other ones of their place, the first one before the others.
    property var fronts: []
    // A drag in a strip moves a column to the place of another one.
    property bool movesColumns: false

    readonly property bool scrolling: map !== null && map.mode === 2
    readonly property bool vertical: scrolling && map.lens?.vertical === true
    // The windows of the map, and then the other ones.
    readonly property var windows: windowsOf(map, floating, minimized)
    readonly property var cells: Array.from(map?.cells ?? []).filter(cell => cell)

    // A map can have the columns of a strip and not know their windows. They are only in the picture.
    readonly property var _nameless: Array.from(map?.windows ?? []).filter(window => window && !window.windowId)
    // The places of the picture: `window` is null for an empty zone, and `cellId` is empty for a window
    // that is in no cell.
    // `asking` has the windows behind this one, in its zone or its tab group, that want attention. `urgent` tells that
    // the window or one behind it in its zone wants attention. It does not tell about a tab, because a view
    // can show the tabs with their own dots.
    // `key` stays with the window, or with the cell when it has none.
    readonly property var places: {
        const keys = new Set();
        const keyOf = (window, cell) => {
            const name = window ? "window:" + window.windowId : "cell:" + cell.id;
            let key = name;
            for (let next = 2; keys.has(key); ++next)
                key = name + "#" + next;
            keys.add(key);
            return key;
        };
        const place = (rect, shown, cell) => {
            const window = cell ? _withOwnUrgency(shown) : shown, asking = window ? _askingBehind(window, cell) : [];
            return {
                "x": rect.x,
                "y": rect.y,
                "w": rect.w,
                "h": rect.h,
                "window": window,
                "asking": asking,
                "urgent": window?.urgent === true || !scrolling && asking.length > 0,
                "key": keyOf(window, cell),
                "cellId": cell ? String(cell.id) : "",
                "number": map?.mode === 0 && cell?.zoneNumber > 0 ? String(cell.zoneNumber) : ""
            };
        };
        if (scrolling)
            return _stripOf(windows.concat(_nameless), fronts).map(window => place(window, window, null));
        const zones = cells.map(cell => [cell, _windowIn(cell, cells, windows, minimized, fronts)]).filter(entry => entry[1] !== null || map?.mode === 0).map(entry => place(entry[0], entry[1], entry[0]));
        return zones.concat(Array.from(floating).map(entry => place(entry, Object.assign({}, entry, {
                "windowId": windows.find(window => isSame(window, entry))?.windowId ?? entry.windowId
            }), null)));
    }
    // Where the strip starts and how long it is, in parts of the screen.
    readonly property var extent: scrolling ? _extentOf(places, vertical) : ({
            "first": 0,
            "length": 1
        })
    // The keys of the places. A Repeater makes all of its items again when an array or a number changes,
    // and a press or a drag then ends. A change here touches only its own item.
    readonly property ListModel keys: ListModel {}

    onPlacesChanged: sync(keys, places.map(place => place.key))
    Component.onCompleted: sync(keys, places.map(place => place.key))

    function sync(model: ListModel, keys: var) {
        for (let at = model.count - 1; at >= 0; --at) {
            if (!keys.includes(model.get(at).key))
                model.remove(at);
        }
        keys.forEach((key, at) => {
            for (let from = at; from < model.count; ++from) {
                if (model.get(from).key === key) {
                    if (from !== at)
                        model.move(from, at, 1);
                    return;
                }
            }
            model.insert(at, {
                "key": key
            });
        });
    }

    // ── Names ───────────────────────────────────────────────────────────────

    function appNameOf(entry: var): string {
        const id = String(entry?.appId || entry?.label || "").replace(/\.desktop$/, "").split(".").pop();
        return id ? id.charAt(0).toUpperCase() + id.slice(1).replace(/[-_]/g, " ") : qsTr("Window");
    }
    function titleOf(entry: var): string {
        return String(entry?.title || "") || appNameOf(entry);
    }
    // The icon of an app can have a different name than the app. The placement service gives the name of the
    // desktop file as the name of the icon. That is the id of the app, which can have other capital letters.
    function iconOf(entry: var): string {
        const id = String(entry?.appId ?? ""), icon = String(entry?.iconName ?? "").replace(/\.desktop$/i, "");
        void appsModel?.items;
        if (icon !== "" && icon.toLowerCase() !== id.replace(/\.desktop$/i, "").toLowerCase())
            return icon;
        const app = id !== "" && typeof appsModel?.appById === "function" ? appsModel.appById(id) : null;
        return String(app?.desktopIcon || icon || id);
    }
    // What the picture does not say in words.
    function stateOf(entry: var): string {
        const parts = [entry?.title ? appNameOf(entry) : ""];
        if (entry?.urgent)
            parts.push(qsTr("needs attention"));
        if (entry?.minimized)
            parts.push(qsTr("minimized"));
        else if (entry?.offscreen)
            parts.push(qsTr("off the screen"));
        else if (entry?.hidden)
            parts.push(qsTr("behind another tab"));
        // The picture of a strip has no place for a window that floats.
        if (entry?.floating && scrolling)
            parts.push(qsTr("floating"));
        return parts.filter(part => part !== "").join(", ");
    }

    // The state of a window, and which windows behind it want attention. Those have no place of their own.
    function _describe(window: var, asking: var): string {
        const behind = scrolling ? qsTr("tabs that need attention: %1") : qsTr("windows behind it that need attention: %1");
        return [stateOf(window), asking.length > 0 ? behind.arg(asking.map(entry => titleOf(entry)).join(", ")) : ""].filter(part => part !== "").join(", ");
    }
    function describePlace(place: var): string {
        return _describe(place.window, place.asking);
    }
    // A window can fill more than one zone, with a different window behind it in each.
    function describe(window: var): string {
        const own = places.filter(place => place.window && place.window.windowId === window?.windowId);
        const asking = [].concat(...own.map(place => place.asking));
        return _describe(window, asking.filter((entry, at) => asking.findIndex(other => other.windowId === entry.windowId) === at));
    }

    // Where a window is when it is not on the screen: "minimized", or "before" or "after" the part that
    // the screen shows. A window can also be urgent there, so that is a value of its own.
    function placeOf(entry: var): string {
        if (entry?.minimized)
            return "minimized";
        if (!entry?.offscreen)
            return "";
        return entry.x + entry.w <= 0 || entry.y + entry.h <= 0 ? "before" : "after";
    }

    // The map gives a window the id "app|window", and another source can give only the last part.
    function isSame(window: var, entry: var): bool {
        const id = String(window?.windowId ?? ""), other = String(entry?.windowId ?? "");
        return id !== "" && other !== "" && (id === other || id.endsWith("|" + other) || other.endsWith("|" + id));
    }

    function _isDown(window: var, minimized: var): bool {
        return window?.minimized === true || Array.from(minimized ?? []).some(entry => isSame(window, entry));
    }

    function windowsOf(map: var, floating: var, minimized: var): var {
        // A window with no id cannot be opened or moved, so it has no row.
        const own = Array.from(map?.windows ?? Array.from(map?.cells ?? []).filter(cell => cell?.occupied)).filter(window => window?.windowId);
        // More than one cell can name a window.
        const all = own.filter((window, at) => own.findIndex(other => other.windowId === window.windowId) === at).map(window => window.minimized !== true && _isDown(window, minimized) ? Object.assign({}, window, {
                "minimized": true
            }) : window);
        for (const entry of [...(floating ?? []), ...(minimized ?? [])]) {
            if (String(entry?.windowId ?? "") !== "" && !all.some(window => isSame(window, entry)))
                all.push(entry);
        }
        return _withActiveTabs(all);
    }

    // ── The picture ─────────────────────────────────────────────────────────

    function _isOnStrip(window: var): bool {
        return !window.minimized && !window.floating && window.w > 0 && window.h > 0;
    }
    // The windows of a strip that are on it. A column of tabs shows one window: the first one of `fronts`,
    // or its active one.
    function _stripOf(windows: var, fronts: var): var {
        const shown = windows.filter(window => _isOnStrip(window));
        const tabs = fronts.map(id => shown.find(window => window.windowId === id && window.hidden)).filter(tab => tab);
        return shown.filter(window => {
            const tab = tabs.find(entry => entry.columnIndex === window.columnIndex);
            return tab ? window === tab : !window.hidden;
        });
    }
    // The map can miss that the active tab of a column is minimized. The first other tab is the active one then,
    // as in the map.
    function _withActiveTabs(windows: var): var {
        const shown = windows.filter(window => _isOnStrip(window));
        return windows.map(window => {
            const column = window.hidden ? shown.filter(entry => entry.columnIndex === window.columnIndex) : [];
            return column[0] === window && column.every(entry => entry.hidden) ? Object.assign({}, window, {
                "hidden": false
            }) : window;
        });
    }
    // Where a strip starts and how long it is, in parts of the screen.
    function _extentOf(strip: var, vertical: bool): var {
        const first = Math.min(0, ...strip.map(window => vertical ? window.y : window.x));
        const end = Math.max(1, ...strip.map(window => vertical ? window.y + window.h : window.x + window.w));
        return {
            "first": first,
            "length": end - first
        };
    }
    // The window that a cell shows. A zone can have more windows than the one that its cell names, and
    // the first one of `fronts` is in front. A minimized one is not in it.
    //
    // A window that a cell of `cells` names is in that cell only. When two windows change places, the
    // cells are new before the windows are, and one window must not take both places then. A window that
    // fills more than one zone can be named by one of them and be behind another window in the next one.
    function _windowIn(cell: var, cells: var, windows: var, minimized: var, fronts: var): var {
        const own = cell.occupied !== false && cell.windowId && !_isDown(cell, minimized) ? cell : null;
        const others = windows.filter(window => _isIn(window, cell) && !_isDown(window, minimized));
        const front = fronts.map(id => others.find(window => window.windowId === id)).find(window => window?.windowId && (window.zoneIds?.length > 1 || !cells.some(entry => entry.windowId === window.windowId)));
        return front ?? own ?? others[0] ?? null;
    }
    // The windows of a map for a LayoutPreview. A strip shows all of its columns.
    function pictureOf(map: var, floating: var, minimized: var, selectedId: string): var {
        let shown = [];
        if (map?.mode === 2) {
            const vertical = map.lens?.vertical === true;
            const strip = _stripOf(_withActiveTabs(Array.from(map.windows ?? []).filter(window => !_isDown(window, minimized))), [selectedId]);
            const extent = _extentOf(strip, vertical);
            shown = strip.map(window => Object.assign({}, window, vertical ? {
                    "y": (window.y - extent.first) / extent.length,
                    "h": window.h / extent.length
                } : {
                    "x": (window.x - extent.first) / extent.length,
                    "w": window.w / extent.length
                }));
        } else {
            const all = Array.from(map?.windows ?? []);
            const cells = Array.from(map?.cells ?? []).filter(cell => cell);
            for (const cell of cells) {
                const window = _windowIn(cell, cells, all, minimized, [selectedId]);
                if (window)
                    shown.push(Object.assign({}, window, {
                        "x": cell.x,
                        "y": cell.y,
                        "w": cell.w,
                        "h": cell.h
                    }));
            }
        }
        // The last one is on top: the window of the cursor, and below it the focused one, as in the map.
        const rankOf = window => isSame(window, {
                "windowId": selectedId
            }) ? 2 : window.focused ? 1 : 0;
        const loose = map?.mode === 2 ? [] : Array.from(floating ?? []);
        // Not with sort(), which does not keep the order of equal entries here.
        return shown.concat(...[0, 1, 2].map(rank => loose.filter(window => rankOf(window) === rank))).map(window => ({
                    "x": window.x,
                    "y": window.y,
                    "w": window.w,
                    "h": window.h,
                    "source": iconOf(window),
                    "focused": selectedId !== "" && isSame(window, {
                        "windowId": selectedId
                    })
                }));
    }

    // ── The drag ────────────────────────────────────────────────────────────

    // A zone can have more windows than the one that its cell names, and a window can fill more than one
    // zone. A map that tells only the first zone of a window has no `zoneIds`.
    function _isIn(window: var, cell: var): bool {
        const zones = Array.from(window?.zoneIds ?? []);
        return zones.length > 0 ? zones.includes(cell.id) : cell.zoneNumber > 0 && window?.zoneNumber === cell.zoneNumber;
    }
    // The map tells for a zone that one of its windows wants attention, not which one.
    function _withOwnUrgency(shown: var): var {
        const own = shown?.windowId ? windows.find(window => window.windowId === shown.windowId) : null;
        return own && (own.urgent === true) !== (shown.urgent === true) ? Object.assign({}, shown, {
            "urgent": own.urgent === true
        }) : shown;
    }
    function _askingBehind(front: var, cell: var): var {
        const behind = cell ? windows.filter(window => _isIn(window, cell) && !_isDown(window, minimized)) : tabsOf(front);
        return behind.filter(window => window.urgent === true && window.windowId !== front.windowId);
    }
    function _holds(cell: var, windowId: string): bool {
        return cell.windowId === windowId || _isIn(windows.find(window => window.windowId === windowId), cell);
    }
    function isInMap(windowId: string): bool {
        return Array.from(map?.windows ?? cells).some(window => window?.windowId === windowId);
    }

    // A cell, the strip or a position of the picture has the window. It can be behind another window of its zone or
    // its column, and it can be on a part of the strip that the screen does not show.
    function hasPlace(window: var): bool {
        if (scrolling)
            return _isOnStrip(window);
        return cells.some(cell => _holds(cell, window.windowId)) || Array.from(floating).some(entry => isSame(window, entry));
    }
    // The windows of the tab group that shows this window, or an empty list.
    function tabsOf(window: var): var {
        if (!scrolling || !(window?.columnIndex >= 0))
            return [];
        const column = windows.filter(entry => entry.columnIndex === window.columnIndex && !entry.minimized);
        return column.length > 1 && column.some(entry => entry.hidden) ? column : [];
    }

    // The target of the window at a position in parts of the screen: `kind` is "", "cell", "tab" or
    // "column", and `id` is the cell or the window there. `asTab` puts the window into the column of a strip.
    function dropAt(windowId: string, x: real, y: real, asTab: bool): var {
        const nowhere = {
            "kind": "",
            "id": ""
        };
        const under = places.find(place => (scrolling || place.cellId !== "") && x >= place.x && x < place.x + place.w && y >= place.y && y < place.y + place.h);
        if (!under)
            return nowhere;
        if (scrolling) {
            const from = Number(windows.find(window => window.windowId === windowId)?.columnIndex ?? -1);
            const to = Number(under.window.columnIndex ?? -1);
            if (!under.window.windowId || under.window.windowId === windowId || to < 0 || to === from || !asTab && !(movesColumns && from >= 0))
                return nowhere;
            return {
                "kind": asTab ? "tab" : "column",
                "id": String(under.window.windowId)
            };
        }
        // A tile layout swaps two of its windows. A zone also takes a window that is in no zone.
        const own = cells.filter(cell => _holds(cell, windowId)).map(cell => String(cell.id));
        return !own.includes(under.cellId) && (own.length > 0 || map.mode === 0) ? {
            "kind": "cell",
            "id": under.cellId
        } : nowhere;
    }
    // The place of a target.
    function placeOfDrop(target: var): var {
        return places.find(place => target.kind === "cell" ? place.cellId === target.id : ["tab", "column"].includes(target.kind) && place.window.windowId === target.id) ?? null;
    }
    // Moves the window to a target of dropAt().
    function drop(windowId: string, target: var) {
        if (target.kind === "tab") {
            map.tabCell(windowId, target.id);
            return;
        }
        if (target.kind === "column") {
            map.moveCell(windowId, target.id);
            return;
        }
        if (target.kind !== "cell")
            return;
        const own = String(cells.find(cell => cell.windowId === windowId)?.id ?? "");
        // A cell can name a window that its place does not show, for example a minimized one. The two
        // do not change places then.
        const cell = cells.find(entry => String(entry.id) === target.id);
        const shown = placeOfDrop(target)?.window;
        const swaps = String(shown?.windowId ?? "") === (cell?.occupied !== false ? String(cell?.windowId ?? "") : "");
        if (own !== "" && (swaps || map.mode !== 0))
            map.moveCell(own, target.id);
        else
            map.placeNavigationWindowInZone(windowId, target.id);
    }
}
