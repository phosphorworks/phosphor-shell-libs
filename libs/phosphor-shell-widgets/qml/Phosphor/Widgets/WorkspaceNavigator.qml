// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Templates as T
import Phosphor.Design as Design

// The windows of a workspace: a small picture of the screen, and the names of the windows beside it.
//
// A press on a window gives it the focus. The arrow keys, Home and End move a cursor through the
// windows, and Enter gives the focus. A press on an empty zone puts the selected window there. A drag
// moves a window: to a zone or to the place of another window, with Shift to a column of the strip,
// where it becomes a tab, or to a workspace of the owner (see `dropDesktop`). Escape ends the drag.
// A card with the name of the window is at the target, or below the pointer. Over a workspace, the owner shows the card.
//
// In the scrolling mode the strip is wider than the picture, and the bar below it shows the part in
// view. While that part is not the screen, a frame shows the screen. The windows off the screen are dim.
//
// A window that needs the user has the red dot. A name in the list has an icon at its end when its
// window is not on the screen: minimize, or an arrow to its side.
//
// A Control, not a FocusScope: the focus reason tells Tab from a click. The navigator is one Tab
// stop, and its rows and windows take no focus.
T.Control {
    id: root

    property var map: null
    // The windows that no layout places, with their positions on the screen, from 0 to 1. The map does
    // not know these positions, and in some modes it does not have the windows.
    property var floating: []
    // The minimized windows. The map marks them only in the scrolling mode, and it can miss them.
    property var minimized: []
    property bool selectOnly: false
    property bool livePreviews: true
    // The list of the apps, if the owner has one: `items` and `appById(id)`, which gives `desktopIcon`.
    property QtObject appsModel: null
    property string selectedId: ""

    readonly property bool scrolling: map !== null && map.mode === 2
    readonly property bool verticalScrolling: scrolling && map.lens?.vertical === true
    // The windows of the map, and then the other ones.
    readonly property var windows: windowsOf(map, floating, minimized)
    readonly property int selectedIndex: windows.findIndex(window => window.windowId === selectedId)
    readonly property var selectedWindow: selectedIndex >= 0 ? windows[selectedIndex] : null
    readonly property bool wide: width >= 480

    // The window that a drag moves now, and the position of the pointer in this item. The owner sets
    // `dropDesktop` to the index of the workspace at that position, or to -1.
    readonly property string draggedId: _dragId
    readonly property var draggedWindow: _dragId === "" ? null : windows.find(window => window.windowId === _dragId) ?? null
    readonly property point dragPoint: _dragPoint
    property int dropDesktop: -1
    // The item that cuts this one, for example a panel that scrolls. A drag has no target outside of it.
    property Item viewport: null

    signal activated(string windowId)
    // The user opens a window that the map does not have.
    signal windowRequested(string windowId)

    readonly property var _cells: Array.from(map?.cells ?? []).filter(cell => cell)

    implicitWidth: 616
    implicitHeight: body.implicitHeight
    focusPolicy: Qt.TabFocus

    Accessible.role: Accessible.List
    Accessible.name: qsTr("Windows")
    Accessible.description: {
        const keys = qsTr("The arrow keys select a window, and Enter gives it the focus");
        if (!selectedWindow)
            return "";
        const place = qsTr("%1 of %2", "the position of a window in the list").arg(selectedIndex + 1).arg(windows.length);
        return [titleOf(selectedWindow), stateOf(selectedWindow), place, keys].filter(part => part !== "").join(", ");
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
    function _isSame(window: var, entry: var): bool {
        const id = String(window?.windowId ?? ""), other = String(entry?.windowId ?? "");
        return id !== "" && other !== "" && (id === other || id.endsWith("|" + other) || other.endsWith("|" + id));
    }

    function _isDown(window: var, minimized: var): bool {
        return window?.minimized === true || Array.from(minimized ?? []).some(entry => _isSame(window, entry));
    }

    function windowsOf(map: var, floating: var, minimized: var): var {
        // A window with no id cannot be opened or moved, so it has no row.
        const own = Array.from(map?.windows ?? Array.from(map?.cells ?? []).filter(cell => cell?.occupied)).filter(window => window?.windowId);
        // More than one cell can name a window.
        const all = own.filter((window, at) => own.findIndex(other => other.windowId === window.windowId) === at).map(window => window.minimized !== true && _isDown(window, minimized) ? Object.assign({}, window, {
                "minimized": true
            }) : window);
        for (const entry of [...(floating ?? []), ...(minimized ?? [])]) {
            if (String(entry?.windowId ?? "") !== "" && !all.some(window => _isSame(window, entry)))
                all.push(entry);
        }
        return all;
    }

    // ── The picture ─────────────────────────────────────────────────────────

    // The windows of a strip that are on it. A column of tabs shows one window: the first one of `fronts`,
    // or its active one.
    function _stripOf(windows: var, fronts: var): var {
        const tabs = fronts.map(id => windows.find(window => window.windowId === id && window.hidden)).filter(tab => tab);
        return windows.filter(window => {
            const tab = tabs.find(entry => entry.columnIndex === window.columnIndex);
            return !window.minimized && !window.floating && window.w > 0 && window.h > 0 && (tab ? window === tab : !window.hidden);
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
            const strip = _stripOf(Array.from(map.windows ?? []).filter(window => !_isDown(window, minimized)), [selectedId]);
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
        const rankOf = window => _isSame(window, {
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
                    "focused": selectedId !== "" && _isSame(window, {
                        "windowId": selectedId
                    })
                }));
    }

    // The windows in front of the other ones of their place. The window of a drag stays there until the
    // drag ends.
    readonly property var _fronts: [_dragId, selectedId]
    // A map can have the columns of a strip and not know their windows. They are only in the picture.
    readonly property var _nameless: Array.from(map?.windows ?? []).filter(window => window && !window.windowId)
    // The places of the picture: `window` is null for an empty zone, and `cellId` is empty for a window
    // that is in no cell.
    // `key` stays with the window, or with the cell when it has none.
    readonly property var _places: {
        const keys = new Set();
        const keyOf = (window, cell) => {
            const name = window ? "window:" + window.windowId : "cell:" + cell.id;
            let key = name;
            for (let next = 2; keys.has(key); ++next)
                key = name + "#" + next;
            keys.add(key);
            return key;
        };
        const place = (rect, window, cell) => ({
                    "x": rect.x,
                    "y": rect.y,
                    "w": rect.w,
                    "h": rect.h,
                    "window": window,
                    "key": keyOf(window, cell),
                    "cellId": cell ? String(cell.id) : "",
                    "number": map?.mode === 0 && cell?.zoneNumber > 0 ? String(cell.zoneNumber) : ""
                });
        if (scrolling)
            return _stripOf(windows.concat(_nameless), _fronts).map(window => place(window, window, null));
        const cells = _cells.map(cell => [cell, _windowIn(cell, _cells, windows, minimized, _fronts)]).filter(entry => entry[1] !== null || map.mode === 0).map(entry => place(entry[0], entry[1], entry[0]));
        return cells.concat(Array.from(floating).map(entry => place(entry, Object.assign({}, entry, {
                "windowId": windows.find(window => _isSame(window, entry))?.windowId ?? entry.windowId
            }), null)));
    }
    // The keys of the places and of the rows. A Repeater makes all of its items again when an array
    // or a number changes, and a press or a drag then ends. A change here touches only its own item.
    ListModel {
        id: placeKeys
    }
    ListModel {
        id: rowKeys
    }
    function _sync(model: ListModel, keys: var) {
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
    on_PlacesChanged: _sync(placeKeys, _places.map(place => place.key))

    readonly property var _extent: scrolling ? _extentOf(_places, verticalScrolling) : ({
            "first": 0,
            "length": 1
        })
    // The leading edge of the part in view, from the start of the strip. It is the part on the screen,
    // until the user moves it.
    property real _view: 0
    property bool _followsScreen: true

    function _applyView() {
        const at = Math.max(0, Math.min(_extent.length - 1, _view));
        strip.contentX = scrolling && !verticalScrolling ? at * screen.width : 0;
        strip.contentY = verticalScrolling ? at * screen.height : 0;
    }
    // The strip changed. The part in view stays, also when the selection is not in it.
    function _keepView() {
        _view = _followsScreen ? -_extent.first : Math.max(0, Math.min(_extent.length - 1, _view));
        _applyView();
    }
    function _reveal() {
        if (_followsScreen)
            _view = -_extent.first;
        const place = scrolling && !_followsScreen ? _places.find(entry => entry.window.windowId === selectedId) : null;
        if (place) {
            const start = (verticalScrolling ? place.y : place.x) - _extent.first;
            const end = start + (verticalScrolling ? place.h : place.w);
            _view = Math.max(0, Math.min(start, Math.max(_view, end - 1)));
        }
        _applyView();
    }

    // ── The selection ───────────────────────────────────────────────────────

    // True when the keyboard put the cursor on the selection: Tab or Backtab into the navigator, or a
    // key that moves. A click, the first selection, a new opening and the loss of focus make it a
    // selection only.
    property bool _keyCursor: false
    readonly property bool _cursorShown: _keyCursor && Window.activeFocusItem === root

    // True while the selection is only the first window, because no window had the focus. The focus can
    // come after the windows, as it does when the workspace changes. The keyboard cursor then goes with
    // it, because the user did not put it on the first window.
    property bool _awaitsFocus: false
    // True when the user moved the strip after the first selection.
    property bool _stripMoved: false

    function _moveByKey(index: int) {
        _keyCursor = true;
        select(index);
    }
    // The picture goes to the window that the user selects, and no longer follows the screen.
    function select(index: int) {
        _followsScreen = false;
        _select(index);
    }
    function _select(index: int) {
        _awaitsFocus = false;
        if (!windows.length) {
            selectedId = "";
            return;
        }
        const next = Math.max(0, Math.min(windows.length - 1, index));
        selectedId = windows[next].windowId;
        _showRow();
        _reveal();
    }
    // With no height, the list would put the row at its top and hide the rows before it.
    function _showRow() {
        if (selectedIndex >= 0 && _dragId === "" && titles.height > 0)
            titles.positionViewAtIndex(selectedIndex, ListView.Contain);
    }
    function _isInMap(windowId: string): bool {
        return Array.from(map?.windows ?? _cells).some(window => window?.windowId === windowId);
    }
    // An empty zone takes the window of the cursor. It cannot show a minimized one, so it does not take it.
    readonly property bool _canPlace: selectedWindow !== null && selectedWindow.minimized !== true && _isInMap(selectedId)
    function openSelection() {
        if (!selectedWindow || !map)
            return;
        const id = selectedId;
        if (!_isInMap(id))
            windowRequested(id);
        else if (typeof map.activateNavigationWindow === "function")
            map.activateNavigationWindow(id);
        else
            map.activate(selectedWindow.id);
        activated(id);
    }
    function choose(index: int) {
        _keyCursor = false;
        select(index);
        if (!selectOnly)
            openSelection();
    }
    function _choosePlace(place: var) {
        const index = place.window ? windows.findIndex(window => window.windowId === place.window.windowId) : -1;
        if (index >= 0)
            choose(index);
        else if (place.window)
            map.activate(place.window.id);
        else if (!selectedWindow)
            map.activate(place.cellId);
        else if (_canPlace)
            map.placeNavigationWindowInZone(selectedId, place.cellId);
    }
    function reconcile() {
        const focused = windows.findIndex(window => window.focused);
        if (selectedIndex < 0) {
            // The window of the cursor went. While the navigator has the focus, the cursor goes to the
            // next selection.
            if (!activeFocus)
                _keyCursor = false;
            _select(Math.max(0, focused));
            _awaitsFocus = focused < 0;
            _stripMoved = false;
            return;
        }
        if (_awaitsFocus && focused >= 0) {
            if (!_stripMoved && _dragId === "") {
                _select(focused);
                return;
            }
            // The strip stays where the user moved it, and below a drag.
            _awaitsFocus = false;
            selectedId = windows[focused].windowId;
        }
        // The list stays where the user scrolled it.
        _keepView();
    }
    // Timers of the navigator, not Qt.callLater(): a timer goes with the navigator, so no call comes
    // after the navigator is gone.
    Timer {
        id: reconcileLater

        interval: 0
        onTriggered: root.reconcile()
    }
    Timer {
        id: showRowLater

        interval: 0
        onTriggered: root._showRow()
    }

    // The map stays the same object when the workspace changes.
    readonly property int _desktop: map?.currentDesktop ?? -1

    on_DesktopChanged: {
        cancelDrag();
        _followsScreen = true;
        reconcileLater.restart();
    }
    onWindowsChanged: {
        _sync(rowKeys, windows.map(window => String(window.windowId)));
        if (_dragId !== "" && !windows.some(window => window.windowId === _dragId))
            cancelDrag();
        reconcileLater.restart();
    }
    onVisualFocusChanged: if (visualFocus) {
        _keyCursor = true;
        // The user has the cursor on this window now.
        _awaitsFocus = false;
    }
    onActiveFocusChanged: if (!activeFocus)
        _keyCursor = false
    onVisibleChanged: {
        _keyCursor = false;
        if (!visible)
            cancelDrag();
    }
    onMapChanged: {
        cancelDrag();
        _followsScreen = true;
        reconcileLater.restart();
    }
    onScrollingChanged: {
        cancelDrag();
        _followsScreen = true;
        reconcileLater.restart();
    }
    Component.onCompleted: {
        _sync(placeKeys, _places.map(place => place.key));
        _sync(rowKeys, windows.map(window => String(window.windowId)));
        reconcile();
    }

    // ── The drag ────────────────────────────────────────────────────────────

    property WindowDrag _drag: null
    property string _dragId: ""
    property point _dragPoint: Qt.point(-1, -1)
    property bool _dragShift: false
    readonly property bool _overPicture: _dragId !== "" && dropDesktop < 0 && strip.contains(root.mapToItem(strip, _dragPoint)) && (viewport === null || viewport.contains(root.mapToItem(viewport, _dragPoint)))
    // Where the window goes: `kind` is "", "cell", "tab" or "desktop".
    readonly property var _drop: {
        const nowhere = {
            "kind": "",
            "id": ""
        };
        if (_dragId === "")
            return nowhere;
        if (dropDesktop >= 0)
            return {
                "kind": dropDesktop === map?.currentDesktop ? "" : "desktop",
                "id": String(dropDesktop)
            };
        if (!_overPicture)
            return nowhere;
        const point = root.mapToItem(strip, _dragPoint);
        const x = (point.x + strip.contentX - screen.x) / screen.width + (scrolling && !verticalScrolling ? _extent.first : 0);
        const y = (point.y + strip.contentY - screen.y) / screen.height + (verticalScrolling ? _extent.first : 0);
        const under = _places.find(place => (scrolling || place.cellId !== "") && x >= place.x && x < place.x + place.w && y >= place.y && y < place.y + place.h);
        if (!under)
            return nowhere;
        if (scrolling) {
            const from = Number(windows.find(window => window.windowId === _dragId)?.columnIndex ?? -1);
            const to = Number(under.window.columnIndex ?? -1);
            return _dragShift && under.window.windowId && under.window.windowId !== _dragId && to >= 0 && to !== from ? {
                "kind": "tab",
                "id": String(under.window.windowId)
            } : nowhere;
        }
        // A tile layout swaps two of its windows. A zone also takes a window that is in no zone.
        const own = _cells.filter(cell => _holds(cell, _dragId)).map(cell => String(cell.id));
        return !own.includes(under.cellId) && (own.length > 0 || map.mode === 0) ? {
            "kind": "cell",
            "id": under.cellId
        } : nowhere;
    }

    // A zone can have more windows than the one that its cell names, and a window can fill more than one
    // zone. A map that tells only the first zone of a window has no `zoneIds`.
    function _isIn(window: var, cell: var): bool {
        const zones = Array.from(window?.zoneIds ?? []);
        return zones.length > 0 ? zones.includes(cell.id) : cell.zoneNumber > 0 && window?.zoneNumber === cell.zoneNumber;
    }
    function _holds(cell: var, windowId: string): bool {
        return cell.windowId === windowId || _isIn(windows.find(window => window.windowId === windowId), cell);
    }
    // The panel can scroll below a pointer that does not move.
    Connections {
        target: root._drag ? root.viewport : null
        ignoreUnknownSignals: true

        function onContentYChanged() {
            root._drag.follow();
        }
    }

    function _cellOf(windowId: string): string {
        return String(_cells.find(cell => cell.windowId === windowId)?.id ?? "");
    }
    function cancelDrag() {
        _drag = null;
        _dragId = "";
        _dragShift = false;
    }
    function _finishDrag() {
        const drop = _drop, id = _dragId, own = _cellOf(id);
        // A cell can name a window that its place does not show, for example a minimized one. The two
        // do not change places then.
        const cell = _cells.find(entry => String(entry.id) === drop.id);
        const shown = _places.find(entry => entry.cellId === drop.id)?.window;
        const swaps = String(shown?.windowId ?? "") === (cell?.occupied !== false ? String(cell?.windowId ?? "") : "");
        cancelDrag();
        if (drop.kind === "desktop")
            map.moveNavigationWindowToDesktop(id, Number(drop.id));
        else if (drop.kind === "tab")
            map.tabCell(id, drop.id);
        else if (drop.kind === "cell" && own !== "" && (swaps || map.mode !== 0))
            map.moveCell(own, drop.id);
        else if (drop.kind === "cell")
            map.placeNavigationWindowInZone(id, drop.id);
    }

    // The handler tells its end before it tells the reason.
    Timer {
        id: dragEnds

        interval: 0
        onTriggered: if (root._dragId !== "" && !(root._drag?.active && root._drag.enabled))
            root.cancelDrag()
    }

    component WindowDrag: DragHandler {
        id: handler

        property string windowId
        // The view that a finger scrolls. A finger then moves no window.
        property bool scrolls: false

        function follow() {
            root._dragPoint = root.mapFromItem(null, centroid.scenePosition);
        }
        // The position and the keys of the last event of the pointer.
        function _read() {
            follow();
            root._dragShift = (centroid.modifiers & Qt.ShiftModifier) !== 0;
        }

        target: null
        enabled: windowId !== "" && root._isInMap(windowId)
        acceptedDevices: scrolls ? PointerDevice.AllDevices & ~PointerDevice.TouchScreen : PointerDevice.AllDevices
        onCentroidChanged: if (active && root._drag === handler)
            _read()
        onActiveChanged: {
            if (active) {
                _read();
                root._dragId = windowId;
                root._drag = handler;
                // Escape and Shift are keys of the drag.
                root.forceActiveFocus(Qt.MouseFocusReason);
            } else if (root._drag === handler) {
                dragEnds.restart();
            }
        }
        // Only the release of the button or of the finger moves the window. A drag also ends when
        // another item takes the pointer, or when the window has no place any more.
        onGrabChanged: (transition, point) => {
            if (root._drag === handler && enabled && transition === PointerDevice.UngrabExclusive && point.state === EventPoint.Released)
                root._finishDrag();
        }
        // The window has no place any more, or its place goes. The drag ends after the places are new,
        // because they need the window of the drag.
        onEnabledChanged: if (!enabled && root._drag === handler)
            dragEnds.restart()
        Component.onDestruction: if (root._drag === handler) {
            root._drag = null;
            dragEnds?.restart();
        }
    }

    Keys.onPressed: event => {
        // The other keys wait until the drag ends.
        if (_dragId !== "" && [Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down, Qt.Key_Home, Qt.Key_End, Qt.Key_Return, Qt.Key_Enter, Qt.Key_Tab, Qt.Key_Backtab].includes(event.key)) {
            event.accepted = true;
            return;
        }
        switch (event.key) {
        case Qt.Key_Escape:
            if (_dragId === "")
                return;
            cancelDrag();
            break;
        case Qt.Key_Shift:
            if (_dragId === "")
                return;
            _dragShift = true;
            break;
        case Qt.Key_Left:
        case Qt.Key_Up:
            _moveByKey(selectedIndex - 1);
            break;
        case Qt.Key_Right:
        case Qt.Key_Down:
            _moveByKey(selectedIndex + 1);
            break;
        case Qt.Key_Home:
            _moveByKey(0);
            break;
        case Qt.Key_End:
            _moveByKey(windows.length - 1);
            break;
        case Qt.Key_Return:
        case Qt.Key_Enter:
            openSelection();
            break;
        default:
            return;
        }
        event.accepted = true;
    }
    Keys.onReleased: event => {
        if (event.key === Qt.Key_Shift && _dragId !== "") {
            _dragShift = false;
            event.accepted = true;
        }
    }

    contentItem: Grid {
        id: body

        columns: root.wide ? 2 : 1
        spacing: Design.Metrics.gapLoose

        Column {
            id: picture

            width: root.wide ? Math.round((root.width - body.spacing) * 0.64) : root.width
            spacing: Design.Metrics.gap

            Rectangle {
                id: canvas

                readonly property real aspect: root.map?.aspect > 0 ? root.map.aspect : 1.6

                objectName: "window-map-picture"
                width: parent.width
                // The part inside the margins has the shape of the screen, so the windows have the same
                // distance from each edge. The picture of a tall or a very wide screen is smaller than that.
                height: Math.round((width - 2 * Design.Metrics.space6) / Math.max(1.6, Math.min(2.4, aspect))) + 2 * Design.Metrics.space6
                radius: Design.Metrics.radiusCard
                color: Design.Theme.card

                Flickable {
                    id: strip

                    objectName: "windowStrip"
                    anchors.fill: parent
                    anchors.margins: Design.Metrics.space6
                    contentWidth: root.verticalScrolling ? width : width + (root._extent.length - 1) * screen.width
                    contentHeight: root.verticalScrolling ? height + (root._extent.length - 1) * screen.height : height
                    interactive: root._extent.length > 1.001
                    // The mouse moves a window. The wheel, a finger and the buttons move the strip.
                    acceptedButtons: Qt.NoButton
                    boundsBehavior: Flickable.StopAtBounds
                    // The ring of the cursor stands outside its window.
                    clip: interactive
                    onMovementStarted: {
                        root._followsScreen = false;
                        root._stripMoved = true;
                    }
                    onContentXChanged: if (moving && !root.verticalScrolling)
                        root._view = contentX / screen.width
                    onContentYChanged: if (moving && root.verticalScrolling)
                        root._view = contentY / screen.height

                    // The wheel of a mouse has one axis.
                    WheelHandler {
                        enabled: strip.interactive && !root.verticalScrolling
                        acceptedDevices: PointerDevice.Mouse
                        onWheel: event => {
                            const by = (event.angleDelta.x || event.angleDelta.y) / 120;
                            root._followsScreen = false;
                            root._stripMoved = true;
                            root._view = Math.max(0, Math.min(root._extent.length - 1, root._view - by * 0.2));
                            root._applyView();
                        }
                    }

                    // The screen: the first one of a strip.
                    Item {
                        id: screen

                        width: Math.min(strip.width, strip.height * canvas.aspect)
                        height: Math.min(strip.height, strip.width / canvas.aspect)
                        x: (strip.width - width) / 2
                        y: (strip.height - height) / 2
                        onWidthChanged: root._applyView()
                        onHeightChanged: root._applyView()

                        Repeater {
                            id: places

                            objectName: "window-map-places"
                            model: placeKeys

                            WindowMapTile {
                                id: tile

                                required property string key
                                readonly property var place: root._places.find(entry => entry.key === key) ?? ({
                                        "x": 0,
                                        "y": 0,
                                        "w": 0,
                                        "h": 0,
                                        "window": null,
                                        "cellId": "",
                                        "number": ""
                                    })
                                readonly property string windowId: String(place.window?.windowId ?? "")
                                readonly property bool chosen: windowId !== "" && windowId === root.selectedId
                                readonly property rect inView: root.scrolling ? Qt.rect(x + screen.x - strip.contentX, y + screen.y - strip.contentY, width, height) : Qt.rect(0, 0, 1, 1)
                                readonly property bool isInView: inView.right > 0 && inView.bottom > 0 && inView.left < strip.width && inView.top < strip.height

                                objectName: "window-map-tile"
                                x: Math.round((place.x - (root.verticalScrolling ? 0 : root._extent.first)) * screen.width) + Design.Metrics.space4
                                y: Math.round((place.y - (root.verticalScrolling ? root._extent.first : 0)) * screen.height) + Design.Metrics.space4
                                width: Math.max(1, Math.round(place.w * screen.width) - 2 * Design.Metrics.space4)
                                height: Math.max(1, Math.round(place.h * screen.height) - 2 * Design.Metrics.space4)
                                // Windows that share a place: the selected one is in front, and then the focused one.
                                z: (place.cellId === "" && !root.scrolling ? 2 : 0) + (chosen ? 1 : place.window?.focused ? 0.5 : 0)
                                windowInfo: place.window
                                number: place.number
                                iconSource: root.iconOf(place.window)
                                label: place.window ? root.titleOf(place.window) : place.number !== "" ? qsTr("Zone %1, empty").arg(place.number) : qsTr("Empty zone")
                                urgent: place.window?.urgent === true
                                description: place.window ? root.stateOf(place.window) : root._canPlace ? qsTr("Puts the selected window here") : ""
                                selected: chosen && !root._cursorShown
                                cursor: chosen && root._cursorShown
                                dragged: windowId !== "" && windowId === root._dragId
                                away: root.scrolling && root.placeOf(place.window) !== ""
                                addsTab: root._drop.kind === "tab"
                                zoneShown: root.map?.mode === 0 && place.cellId !== "" && root._overPicture
                                hasTip: root._dragId === ""
                                dropTarget: root._drop.kind === "cell" ? place.cellId === root._drop.id : root._drop.kind === "tab" && windowId === root._drop.id
                                livePreview: root.livePreviews && isInView
                                drawn: isInView
                                takesWindow: root._canPlace
                                onClicked: root._choosePlace(place)

                                WindowDrag {
                                    windowId: tile.windowId
                                    scrolls: strip.interactive
                                }
                            }
                        }

                        Rectangle {
                            objectName: "window-map-screen"
                            z: 3
                            x: root.verticalScrolling ? 0 : -root._extent.first * parent.width
                            y: root.verticalScrolling ? -root._extent.first * parent.height : 0
                            width: parent.width
                            height: parent.height
                            visible: root.scrolling && root._extent.length > 1.001 && Math.abs(root._view + root._extent.first) > 0.005
                            radius: Design.Metrics.radiusControl
                            color: "transparent"
                            border.width: Design.Metrics.lineWidth
                            border.color: Design.Theme.tint(Design.Theme.text, 0.4)
                        }
                    }
                }

                Design.EmptyState {
                    anchors.centerIn: parent
                    visible: root._places.length === 0
                    iconName: "window"
                    text: root.windows.length === 0 ? qsTr("No windows") : qsTr("No windows on the screen")
                }
            }

            // The part of the strip in view, and the steps to the window before and after.
            Item {
                objectName: "window-map-steps"
                visible: root.scrolling && root.windows.length > 0
                width: parent.width
                height: Design.Metrics.controlHeight

                Design.IconButton {
                    objectName: "window-map-previous"
                    anchors.verticalCenter: parent.verticalCenter
                    iconName: "chevronLeft"
                    rotation: root.verticalScrolling ? 90 : 0
                    text: qsTr("Previous window")
                    enabled: root.selectedIndex > 0
                    opacity: enabled ? 1 : Design.Theme.disabled
                    // The arrow keys do the same. A button that goes off would lose the focus.
                    focusPolicy: Qt.NoFocus
                    onClicked: {
                        root._keyCursor = false;
                        root.select(root.selectedIndex - 1);
                    }
                }

                Rectangle {
                    anchors.centerIn: parent
                    width: 160
                    height: 4
                    radius: 2
                    color: Design.Theme.track

                    Rectangle {
                        objectName: "window-map-view"
                        x: parent.width * Math.max(0, Math.min(1 - 1 / root._extent.length, root._view / root._extent.length))
                        width: parent.width / root._extent.length
                        height: parent.height
                        radius: 2
                        color: Design.Theme.accent
                    }
                }

                Design.IconButton {
                    objectName: "window-map-next"
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    iconName: "chevronRight"
                    rotation: root.verticalScrolling ? 90 : 0
                    text: qsTr("Next window")
                    enabled: root.selectedIndex >= 0 && root.selectedIndex + 1 < root.windows.length
                    opacity: enabled ? 1 : Design.Theme.disabled
                    // The arrow keys do the same. A button that goes off would lose the focus.
                    focusPolicy: Qt.NoFocus
                    onClicked: {
                        root._keyCursor = false;
                        root.select(root.selectedIndex + 1);
                    }
                }
            }
        }

        // The names of the windows. A long list scrolls.
        // The Item holds the scroll bar too, because the grid gives each of its children a cell.
        Item {
            width: root.wide ? root.width - picture.width - body.spacing : root.width
            height: root.wide ? picture.height : Math.min(5, titles.count) * Design.Metrics.listRowHeight

            ListView {
                id: titles

                objectName: "windowTitles"
                anchors.fill: parent
                clip: true
                keyNavigationEnabled: false
                // The mouse moves a window. The wheel and a finger move the list.
                acceptedButtons: Qt.NoButton
                boundsBehavior: Flickable.StopAtBounds
                // Two pixels hide no name, so they need no bar.
                interactive: contentHeight > height + 2
                // A row that goes out of the list during its drag stays, because it has the drag.
                cacheBuffer: root._dragId !== "" ? Math.max(320, contentHeight) : 320
                model: rowKeys
                onHeightChanged: showRowLater.restart()

                // In the margin of the panel, so it covers no row.
                Basic.ScrollBar.vertical: Basic.ScrollBar {
                    id: titlesBar

                    objectName: "window-titles-bar"
                    parent: titles.parent
                    x: titles.x + titles.width
                    y: titles.y
                    height: titles.height
                    width: Design.Metrics.pad - Design.Metrics.space2
                    padding: Design.Metrics.space2
                    policy: titles.interactive ? Basic.ScrollBar.AlwaysOn : Basic.ScrollBar.AlwaysOff
                    // The look of the scroll bar of Phosphor.Style.
                    contentItem: Rectangle {
                        implicitWidth: Design.Metrics.space6
                        radius: width / 2
                        color: titlesBar.pressed ? Design.Theme.text : Design.Theme.muted
                        opacity: titlesBar.hovered || titlesBar.pressed ? 0.8 : 0.45
                    }
                }

                delegate: Item {
                    id: row

                    required property string key
                    readonly property var entry: root.windows.find(window => String(window.windowId) === key) ?? ({})
                    readonly property alias highlighted: line.highlighted
                    readonly property alias text: line.text
                    readonly property alias description: line.description
                    readonly property bool urgent: entry.urgent === true
                    readonly property string place: root.placeOf(entry)

                    width: ListView.view.width
                    height: line.height

                    Design.ListRow {
                        id: line

                        icon: "window"
                        art: AppIcon {
                            source: root.iconOf(row.entry)
                            opacity: row.place === "minimized" ? Design.Theme.disabled : 1
                        }
                        text: root.titleOf(row.entry)
                        description: root.stateOf(row.entry)
                        highlighted: row.key === root.selectedId
                        tabStop: false
                        onClicked: root.choose(root.windows.findIndex(window => window.windowId === row.key))
                    }

                    // At the corner of the icon, as on an app in the dock.
                    Design.Badge {
                        objectName: "window-map-row-urgent"
                        x: Design.Metrics.padRow + Design.Metrics.iconSize + 3 - width
                        y: (Design.Metrics.listRowHeight - Design.Metrics.iconSize) / 2 - 2
                        visible: row.urgent
                    }

                    // The row keeps this place free.
                    Design.Icon {
                        objectName: "window-map-row-place"
                        anchors.right: parent.right
                        anchors.rightMargin: Design.Metrics.padRow
                        anchors.verticalCenter: parent.verticalCenter
                        visible: name !== ""
                        name: row.place === "minimized" ? "minimize" : row.place === "before" ? (root.verticalScrolling ? "arrowUp" : "arrowLeft") : row.place === "after" ? (root.verticalScrolling ? "arrowDown" : "arrowRight") : ""
                        size: Design.Metrics.iconSmall
                        color: Design.Theme.muted
                    }

                    // On the parent of the row. An item in front of the row would keep the press from it.
                    WindowDrag {
                        windowId: String(row.entry.windowId ?? "")
                        scrolls: titles.interactive
                    }

                    PlainToolTip {
                        shown: line.hovered && root._dragId === ""
                        text: line.text
                    }
                }
            }
        }
    }

    WindowDragCard {
        objectName: "window-map-drag-card"
        z: 1
        // At the lower edge of the target, or below the pointer.
        readonly property rect target: {
            const place = root._places.find(entry => root._drop.kind === "cell" ? entry.cellId === root._drop.id : root._drop.kind === "tab" && entry.window.windowId === root._drop.id);
            if (!place)
                return Qt.rect(0, 0, 0, 0);
            const at = root.mapFromItem(canvas, strip.x + screen.x - strip.contentX, strip.y + screen.y - strip.contentY);
            const first = root._extent.first;
            return Qt.rect(at.x + (place.x - (root.verticalScrolling ? 0 : first)) * screen.width, at.y + (place.y - (root.verticalScrolling ? first : 0)) * screen.height, place.w * screen.width, place.h * screen.height);
        }

        x: Math.max(0, Math.min(root.width - width, (target.width > 0 ? target.x + target.width / 2 : root._dragPoint.x) - width / 2))
        y: Math.max(0, Math.min(root.height - height, target.width > 0 ? target.y + target.height - height - Design.Metrics.space12 : root._dragPoint.y + Design.Metrics.space12))
        visible: root.draggedWindow !== null && root._drop.kind !== "desktop"
        room: Math.min(240, root.width)
        text: root.draggedWindow ? root.titleOf(root.draggedWindow) : ""
        iconSource: root.draggedWindow ? root.iconOf(root.draggedWindow) : ""
    }
}
