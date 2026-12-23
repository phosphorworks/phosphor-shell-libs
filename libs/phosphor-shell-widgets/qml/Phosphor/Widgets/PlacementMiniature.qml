// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.Widgets.PlacementMiniature, the placement engine's map in
// miniature.
//
// Draws one screen's placement state from a PlacementMapScreen model:
// the work-area outline, one cell per zone / tile / column in the ramp
// color of its `t`, the white lens over the visible part of a scrolling
// strip, and 1 px gutter columns at the ends for the columns scrolled
// off either side. This is the bar's live map, the launcher's viewfinder
// and the dashboard's grid cell, so it is pure QML over the model and
// nothing else. The live map is the shell's identifying feature.
//
// The map is drawn in two layers. FILLS are per cell, keyed by id: a cell
// that appears enters (scale 0.7 → 1 on the reveal curve and duration,
// which reduced motion shortens), a
// cell that goes releases (opacity to 0 over release_long) and is then
// dropped, and a cell that stays retargets its geometry. EDGES are the
// cell set's lines, kept in their own persistent model and reconciled
// through MiniatureEdges.js on every `changed()`: an edge within 6 % of
// an existing edge of the same orientation retargets, a new edge enters
// (opacity over the reveal duration, staggered 15 ms in reading order,
// capped 150 ms),
// a vanished edge releases (720 ms) and is dropped, and at most two
// generations are drawn, the live one and the releasing one.
// That is what makes a mode morph read as one shape: the 50/50 split
// shared by a snapping layout and a tiling result is handed over, never
// redrawn. `morphing` is true while any edge is entering or releasing.
//
// Cell states:
// - Focused (the focused window): an edge and a 2 px core line along the
//   top in the text role (Appearance.text). It is a state of the window and
//   not keyboard focus, so it shows on a cell of any hue.
// - The cursor of the arrow keys (keyboard focus): 2 px of the ground
//   (`ground`) and then 2 px in the focus role inside the cell. A cell is
//   too small for a ring outside it, and a hue can be the focus color.
// - Hovered: +10 % lightness, and the edge at 100 %.
// - Pressed: the fill at 55 %.
// - Urgent: 1 px of the ground and then a danger edge that pulses from 0.4
//   to 1.0 in 1.2 s (steady under reduced motion). A hue can be the danger
//   color.
// - The target of a drag: an edge in the target role (Spectrum.target).
// - A tab drop: an accent edge and two tab segments in the accent and the
//   target.
// Labels (the app icon, or the first letter of the title) draw only with
// `labels: true`, the expanded height.
//
// Interactions, with `interactive: true`, are reported as signals and the
// host routes each through the model so nothing bypasses the mode router:
// click → cellClicked (activate), double-click → cellClicked for each press
// and then cellDoubleClicked, drag a cell onto another → cellMoved
// (moveCell; a 60 % copy follows the pointer in its hue), Shift-drag onto a
// scrolling column → cellTabbed (tabCell), middle-click →
// cellFloatToggled (toggleFloat), right-click → contextMenuRequested with
// the point in this item's coordinates.
//
// Model contract (a PlacementMapScreen QObject): int mode (0 snapping,
// 1 tiling, 2 scrolling, -1 none), real aspect, var cells (list of {id,
// x, y, w, h, t, occupied, focused, urgent, label, appId, title,
// windowId, stack, stripT, columnIndex} with x/y/w/h as fractions of the
// map), var lens ({x, w} fractions, scrolling only), int overflowLeft,
// int overflowRight (columns wholly off either end of the lens), int
// stripExtentPx, int desktopCount, int currentDesktop, signal changed().
// The miniature reads none of the pixel members; the bar's lens drag does.

import QtQuick
import Phosphor.Theme
import "MiniatureEdges.js" as Edges

Item {
    id: root

    property var model: null
    property real cellRadius: Tokens.radius_mini
    property bool showLens: true
    property bool interactive: false
    // Separate cards share the window palette with the expanded navigator.
    // Composers can retain the continuous, matched-edge map with false.
    property bool separatedCells: true
    // Draw the app glyph (or the title's first letter) in each occupied
    // cell. Only at expanded height.
    property bool labels: false
    // Enable live Wayland window/output thumbnail capture inside cells when
    // visible and sized. Off by default so tiny bar chips stay zero-cost.
    property bool livePreviews: false
    // Optional output connector name for a live output backdrop when
    // `livePreviews` is enabled.
    property string screenName: ""
    // Keyboard-selected cell id, highlighted with the focus stroke when set.
    property string selectedCellId: ""
    // The cell under the button or the finger that is down. Empty for none.
    property string pressedCellId: ""
    // The ground behind the map. It separates the focus and the urgent edge
    // from the hue of a cell.
    property color ground: Appearance.surface
    // Draw the built-in drag ghost inside this miniature. Hosts that render
    // an unclipped drag ghost across a wider surface set this to false.
    property bool showDragGhost: true

    signal cellClicked(string id)
    signal cellDoubleClicked(string id)
    signal cellMoved(string fromId, string toId)
    signal cellTabbed(string fromId, string toId)
    signal cellFloatToggled(string id)
    signal cellDragStarted(string id, real x, real y)
    signal cellDragMoved(string id, real x, real y)
    signal cellDragEnded(string id, real x, real y, bool committed)
    // `x`/`y` in this item's coordinates; `id` is empty off any cell.
    signal contextMenuRequested(string id, real x, real y)

    // Aspect-true: the map is as wide as it is given and as tall as the
    // screen's aspect says. A model-less miniature draws as 16:9.
    readonly property real aspect: model && model.aspect > 0 ? model.aspect : 16 / 9
    implicitWidth: 64
    implicitHeight: implicitWidth / aspect

    readonly property int _overflowLeft: model ? model.overflowLeft : 0
    readonly property int _overflowRight: model ? model.overflowRight : 0
    readonly property bool _scrolling: model ? model.mode === 2 : false
    // The C++ side sends an EMPTY map, not a null, when the strip has no
    // valid lens. An empty object is truthy in JS, so this has to key off
    // content: a bare `model.lens` test leaves a zero-width rect whose
    // 1 px border still paints a stray line down the left edge.
    readonly property var _lens: model && model.lens && Number(model.lens.w) > 0 ? model.lens : null
    readonly property bool vertical: _scrolling && !!(_lens && _lens.vertical)
    // Live cell count, for hosts and tests. Retiring cells are excluded.
    readonly property int liveCount: cellModel.count - _retiring.length
    // Ids currently releasing, kept out of `liveCount` and re-adopted if
    // the id comes back before the release finishes.
    property var _retiring: []

    // The edge layer, for tests: rows are {key, o, pos, start, end,
    // occupied, phase ("enter" | "live" | "release"), delay}.
    readonly property alias edgeModel: edgeModel
    // True while any edge is entering or releasing.
    readonly property bool morphing: _enteringEdges > 0 || _releasingEdges > 0
    property int _enteringEdges: 0
    property int _releasingEdges: 0

    // The drag in flight: the dragged cell, the pointer in map
    // coordinates, Shift-tab intent, and the cell under it.
    property string _dragId: ""
    property real _dragX: 0
    property real _dragY: 0
    property bool _dragShift: false
    property string dropTargetId: ""
    readonly property bool dropAsTab: _dragShift && _canTabDrop(_dragId, dropTargetId)

    ListModel {
        id: cellModel
    }

    ListModel {
        id: edgeModel
    }

    Connections {
        target: root.model
        function onChanged() {
            root._sync();
        }
    }
    onModelChanged: _sync()
    Component.onCompleted: _sync()

    // Structure-axis hue for a gutter column. Columns off either end sit at
    // the ends of the strip, so the k-th off-left column is near cyan and
    // the k-th off-right column near rose.
    function _gutterT(index, side) {
        const total = _overflowLeft + liveCount + _overflowRight;
        if (total <= 1)
            return side < 0 ? 0 : 1;
        const pos = side < 0 ? index : _overflowLeft + liveCount + index;
        return pos / (total - 1);
    }

    function _str(v) {
        return v === undefined || v === null ? "" : String(v);
    }

    function _row(c) {
        return {
            "cellId": String(c.id),
            "cx": Number(c.x) || 0,
            "cy": Number(c.y) || 0,
            "cw": Number(c.w) || 0,
            "ch": Number(c.h) || 0,
            "t": Number(c.t) || 0,
            "colorIndex": c.colorIndex >= 0 ? c.colorIndex : -1,
            "occupied": !!c.occupied,
            "focused": !!c.focused,
            "urgent": !!c.urgent,
            "label": _str(c.label),
            "appId": _str(c.appId),
            "title": _str(c.title),
            "iconName": _str(c.iconName),
            "windowId": _str(c.windowId),
            "columnIndex": (c.columnIndex !== undefined && c.columnIndex !== null) ? Number(c.columnIndex) : -1,
            "retiring": false
        };
    }

    // One-off lookup, for the rare single-row paths. The per-frame paths
    // build an index map instead; see _sync and _syncEdges.
    function _indexOf(id) {
        for (let i = 0; i < cellModel.count; ++i) {
            if (cellModel.get(i).cellId === id)
                return i;
        }
        return -1;
    }

    function _rowDiffers(have, want) {
        for (const k in want) {
            if (have[k] !== want[k])
                return true;
        }
        return false;
    }

    // Diff the model's cell list into cellModel: update rows in place,
    // append new ids, and mark rows whose id is gone as retiring so the
    // delegate can release before _purge drops the row. Then reconcile
    // the edge layer against the new geometry.
    // False once the engine is tearing down (the theme singletons are gone
    // by then). The map is C++ and outlives the engine, and the delegates'
    // own animations finish during teardown too, so a model write can be
    // asked for while the miniature is dying; creating the delegates'
    // deferred animations on a dying context then is a crash, not a
    // TypeError. Every model write checks this first. Nothing to draw.
    // Set at the start of this item's own destruction, which runs before
    // its children (the delegates and their animations) are torn down.
    property bool _dying: false
    Component.onDestruction: {
        root.cancelDrag();
        root._dying = true;
    }

    function _engineAlive() {
        return !root._dying && typeof Motion !== "undefined" && Motion !== null && typeof Theme !== "undefined" && Theme !== null;
    }

    function _sync() {
        if (!_engineAlive())
            return;
        const cells = model && model.cells ? model.cells : [];
        // Cancel an active drag before mutating cellModel so disabling the
        // delegate's DragHandler (empty zone or retiring cell) cannot commit.
        if (_dragId !== "") {
            const dragged = cells.find(c => c && String(c.id) === _dragId);
            if (!dragged || !dragged.occupied)
                _endDrag(false);
        }
        // Index the rows once. Scanning per cell made each sync O(n^2), and
        // this runs on every geometry change the daemon reports.
        const idAt = {};
        for (let i = 0; i < cellModel.count; ++i)
            idAt[cellModel.get(i).cellId] = i;
        const seen = {};
        for (let i = 0; i < cells.length; ++i) {
            const row = _row(cells[i]);
            seen[row.cellId] = true;
            const at = idAt[row.cellId];
            if (at === undefined) {
                cellModel.append(row);
                // Appending shifts no existing index.
                idAt[row.cellId] = cellModel.count - 1;
            } else if (_rowDiffers(cellModel.get(at), row)) {
                // Writing an unchanged row still fires the model's change
                // signal, which re-evaluates every binding in the delegate
                // for nothing.
                cellModel.set(at, row);
            }
        }
        const retiring = [];
        for (let i = 0; i < cellModel.count; ++i) {
            const r = cellModel.get(i);
            if (!seen[r.cellId]) {
                cellModel.setProperty(i, "retiring", true);
                retiring.push(r.cellId);
            }
        }
        _retiring = retiring;
        _syncEdges(cells);
    }

    function _purge(id) {
        if (!_engineAlive())
            return;
        const at = _indexOf(id);
        if (at >= 0 && cellModel.get(at).retiring)
            cellModel.remove(at);
        _retiring = _retiring.filter(x => x !== id);
    }

    // ─── Edge layer ─────────────────────────────────────────────────────
    function _edgeIndex(key) {
        for (let i = 0; i < edgeModel.count; ++i) {
            if (edgeModel.get(i).key === key)
                return i;
        }
        return -1;
    }

    function _syncEdges(cells) {
        const existing = [];
        for (let i = 0; i < edgeModel.count; ++i) {
            const e = edgeModel.get(i);
            existing.push({
                "key": e.key,
                "o": e.o,
                "pos": e.pos,
                "start": e.start,
                "end": e.end,
                "releasing": e.phase === "release"
            });
        }
        const r = Edges.reconcile(existing, Edges.edgesFor(cells));
        // Oldest generation first: gone at once.
        for (const key of r.drop) {
            const at = _edgeIndex(key);
            if (at >= 0) {
                edgeModel.remove(at);
                _releasingEdges = Math.max(0, _releasingEdges - 1);
            }
        }
        // Indexed after the drops, because those are the only writes below
        // that shift a row. retarget and release only setProperty, so the
        // map stays valid for both. Built once: retarget runs for every
        // visible edge on every geometry change.
        const keyAt = {};
        for (let i = 0; i < edgeModel.count; ++i)
            keyAt[edgeModel.get(i).key] = i;
        for (const t of r.retarget) {
            const at = keyAt[t.key];
            if (at === undefined)
                continue;
            const e = edgeModel.get(at);
            if (e.phase === "release") {
                // Re-adopted before its release finished: live again.
                edgeModel.setProperty(at, "phase", "live");
                _releasingEdges = Math.max(0, _releasingEdges - 1);
            }
            edgeModel.setProperty(at, "pos", t.pos);
            edgeModel.setProperty(at, "start", t.start);
            edgeModel.setProperty(at, "end", t.end);
            edgeModel.setProperty(at, "occupied", t.occupied);
        }
        for (const key of r.release) {
            const at = keyAt[key];
            if (at !== undefined && edgeModel.get(at).phase !== "release") {
                if (edgeModel.get(at).phase === "enter")
                    _enteringEdges = Math.max(0, _enteringEdges - 1);
                edgeModel.setProperty(at, "phase", "release");
                _releasingEdges += 1;
            }
        }
        for (const n of r.enter) {
            edgeModel.append({
                "key": n.key,
                "o": n.o,
                "pos": n.pos,
                "start": n.start,
                "end": n.end,
                "occupied": n.occupied,
                "phase": "enter",
                "delay": n.delay
            });
            _enteringEdges += 1;
        }
    }

    function _edgeEntered(key) {
        if (!_engineAlive())
            return;
        const at = _edgeIndex(key);
        if (at >= 0 && edgeModel.get(at).phase === "enter") {
            edgeModel.setProperty(at, "phase", "live");
            _enteringEdges = Math.max(0, _enteringEdges - 1);
        }
    }

    function _edgeReleased(key) {
        if (!_engineAlive())
            return;
        const at = _edgeIndex(key);
        if (at >= 0 && edgeModel.get(at).phase === "release") {
            edgeModel.remove(at);
            _releasingEdges = Math.max(0, _releasingEdges - 1);
        }
    }

    // ─── Drag ───────────────────────────────────────────────────────────
    // The live cell under a point in map coordinates, other than `except`.
    function _cellAt(px, py, except) {
        const fx = root.width > 0 ? px / root.width : -1;
        const fy = root.height > 0 ? py / root.height : -1;
        for (let i = 0; i < cellModel.count; ++i) {
            const c = cellModel.get(i);
            if (c.retiring || c.cellId === except)
                continue;
            if (fx >= c.cx && fx < c.cx + c.cw && fy >= c.cy && fy < c.cy + c.ch)
                return c.cellId;
        }
        return "";
    }

    function _canTabDrop(fromId, toId) {
        if (!_scrolling || fromId === "" || toId === "" || fromId === toId)
            return false;
        const fromIdx = _indexOf(fromId);
        const toIdx = _indexOf(toId);
        if (fromIdx < 0 || toIdx < 0)
            return false;
        const from = cellModel.get(fromIdx);
        const to = cellModel.get(toIdx);
        if (!from || !to || from.retiring || to.retiring)
            return false;
        if (from.windowId === "" || to.columnIndex < 0)
            return false;
        if (from.columnIndex >= 0 && from.columnIndex === to.columnIndex)
            return false;
        return true;
    }

    function setDragShift(shiftHeld) {
        if (_dragId !== "")
            _dragShift = Boolean(shiftHeld);
    }

    function _updateDrag(id, px, py, shiftHeld) {
        const starting = _dragId === "";
        _dragId = id;
        _dragX = px;
        _dragY = py;
        _dragShift = Boolean(shiftHeld);
        dropTargetId = _cellAt(px, py, id);
        if (starting)
            root.cellDragStarted(id, px, py);
        else
            root.cellDragMoved(id, px, py);
    }

    function _endDrag(commit) {
        const from = _dragId;
        const to = dropTargetId;
        const asTab = dropAsTab;
        const px = _dragX;
        const py = _dragY;
        _dragId = "";
        _dragShift = false;
        dropTargetId = "";
        if (from !== "")
            root.cellDragEnded(from, px, py, commit);
        if (commit && from !== "" && to !== "" && from !== to) {
            if (asTab)
                root.cellTabbed(from, to);
            else
                root.cellMoved(from, to);
        }
    }

    function cancelDrag() {
        if (_dragId !== "")
            _endDrag(false);
    }

    // Optional live output backdrop when enabled and bound to an output.
    WindowThumbnail {
        id: outputThumbnail
        objectName: "miniature-output-thumbnail"
        anchors.fill: parent
        screenName: root.screenName
        active: root.livePreviews && root.visible && root.screenName !== "" && root.width >= 32 && root.height >= 24
        visible: active
        fillMode: WindowThumbnail.PreserveAspectCrop
    }

    // Work-area outline.
    Rectangle {
        anchors.fill: parent
        visible: !root.separatedCells
        radius: root.cellRadius
        color: "transparent"
        border.width: 1
        border.color: Qt.rgba(Appearance.text.r, Appearance.text.g, Appearance.text.b, 0.14)
    }

    // Right-click off any cell.
    TapHandler {
        enabled: root.interactive
        acceptedButtons: Qt.RightButton
        onTapped: (eventPoint, button) => root.contextMenuRequested("", eventPoint.position.x, eventPoint.position.y)
    }

    // ─── Fills ──────────────────────────────────────────────────────────
    Repeater {
        id: cells

        model: cellModel
        delegate: Rectangle {
            id: cell

            required property int index
            required property string cellId
            required property real cx
            required property real cy
            required property real cw
            required property real ch
            required property int colorIndex
            required property real t
            required property bool occupied
            required property bool focused
            required property bool urgent
            required property string label
            required property string appId
            required property string title
            required property string iconName
            required property string windowId
            required property bool retiring

            // A handler that goes away tells no end of its press.
            function _releasePress(): void {
                if (root.pressedCellId === cellId)
                    root.pressedCellId = "";
            }
            onRetiringChanged: if (retiring)
                _releasePress()
            Component.onDestruction: _releasePress()

            readonly property string _iconSource: iconName !== "" ? iconName : appId
            readonly property bool _hasLiveFrame: cellThumbnail.hasFrame

            readonly property color _hue: root.separatedCells ? Appearance.windowColor(colorIndex >= 0 ? colorIndex : index) : Spectrum.at(t)
            readonly property bool _hovered: hover.hovered && root.interactive && !retiring
            readonly property bool _pressed: tap.pressed || drag.active
            readonly property bool _dropTarget: root.dropTargetId === cellId
            readonly property bool _tabDropTarget: _dropTarget && root.dropAsTab
            readonly property bool _selected: root.selectedCellId !== "" && root.selectedCellId === cellId && !retiring
            // The cursor needs 8 px: 2 px of the ground and 2 px of the focus
            // on each side.
            readonly property bool _cursorFits: Math.min(width, height) >= 8
            readonly property color _lit: _hovered ? Qt.lighter(_hue, 1.1) : _hue
            // Urgent pulse, 0.4 → 1.0 at 1.2 s; steady under reduced motion.
            property real _pulse: 1

            x: cx * root.width + (root.separatedCells ? 1.5 : 0)
            y: cy * root.height + (root.separatedCells ? 1.5 : 0)
            width: Math.max(1, cw * root.width - (root.separatedCells ? 3 : 0))
            height: Math.max(1, ch * root.height - (root.separatedCells ? 3 : 0))
            radius: root.separatedCells ? Math.min(2, Appearance.radius) : root.cellRadius
            clip: _hasLiveFrame
            color: _hasLiveFrame ? "transparent" : (_tabDropTarget ? Qt.tint(occupied ? Qt.alpha(_lit, root.separatedCells ? 0.35 : 0.55) : "transparent", Qt.alpha(Appearance.accent, StateLayer.dragged)) : occupied ? Qt.alpha(_lit, root.separatedCells ? (_selected ? 0.35 : 0.2) : _pressed || focused || _selected ? 0.55 : 0.40) : (_selected ? Qt.alpha(Appearance.focus, 0.16) : "transparent"))
            // The resting hue edge is the edge layer's; the fill carries
            // only the state signals and the hover lift.
            // The cursor and the urgent state start with an inset of the
            // ground. Their own edges are the rectangles below.
            border.width: root.separatedCells || _dropTarget || _selected || urgent || focused || _hovered ? (_tabDropTarget || _selected ? 2 : 1) : 0
            border.color: _tabDropTarget ? Appearance.accent : _dropTarget ? Spectrum.target : _selected && !_cursorFits ? Appearance.focus : _selected || urgent ? root.ground : focused ? Qt.alpha(Appearance.text, 0.9) : _lit
            transformOrigin: Item.Center

            Accessible.role: Accessible.Button
            // Joined with a comma, not a colon: a screen reader announces
            // the colon, and "Label: payload" is not how the rest of the
            // shell speaks. Translatable, like every other Accessible.name
            // in these libraries.
            Accessible.name: title !== "" ? qsTr("%1, %2", "placement cell: zone label, window title").arg(label).arg(title) : label
            Accessible.focused: cell._selected
            Accessible.onPressAction: {
                if (root.interactive && !cell.retiring)
                    root.cellClicked(cell.cellId);
            }

            SequentialAnimation on _pulse {
                running: cell.urgent && !Motion.reducedMotion && !cell.retiring
                loops: Animation.Infinite
                NumberAnimation {
                    from: 0.4
                    to: 1.0
                    duration: Motion.duration_long_4
                    easing: Motion.decelerated
                }
                NumberAnimation {
                    from: 1.0
                    to: 0.4
                    duration: Motion.duration_long_4
                    easing: Motion.accelerated
                }
                onRunningChanged: {
                    if (!running)
                        cell._pulse = 1;
                }
            }

            WindowThumbnail {
                id: cellThumbnail
                objectName: "miniature-cell-thumbnail"
                anchors.fill: parent
                anchors.margins: cell.border.width
                windowId: cell.windowId
                active: root.livePreviews && root.visible && cell.occupied && !cell.retiring && cell.windowId !== "" && cell.width >= 32 && cell.height >= 24
                visible: active
                fillMode: WindowThumbnail.PreserveAspectCrop
            }

            // The cursor of the arrow keys: 2 px in the focus role inside the
            // 2 px of the ground. A cell under 8 px has no room for both: its
            // own 2 px edge is the cursor then.
            Rectangle {
                objectName: "cell-cursor"
                visible: cell._selected && !cell._dropTarget && cell._cursorFits
                anchors.fill: parent
                anchors.margins: 2
                radius: Math.max(0, parent.radius - 2)
                color: "transparent"
                border.width: 2
                border.color: Appearance.focus
            }

            // Urgent: a danger edge inside the inset of the ground, and inside
            // the cursor when the cell has both.
            Rectangle {
                objectName: "cell-urgent"
                visible: cell.urgent && !cell._dropTarget && Math.min(cell.width, cell.height) >= 2 * anchors.margins + 2
                anchors.fill: parent
                anchors.margins: cell._selected && cell._cursorFits ? 4 : cell._selected ? 2 : 1
                radius: Math.max(0, parent.radius - anchors.margins)
                color: "transparent"
                border.width: 1
                border.color: Qt.alpha(Appearance.danger, cell._pulse)
            }

            // The focused window: a 2 px core line in the text role along the
            // top edge.
            Rectangle {
                visible: (!root.separatedCells || root.height > 90) && !cell._tabDropTarget
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 1
                height: 2
                radius: 1
                color: Appearance.text
                opacity: cell.focused ? 0.9 : 0
                Behavior on opacity {
                    NumberAnimation {
                        duration: cell.focused ? Motion.duration_enter : Motion.duration_release
                        easing: cell.focused ? Motion.enter : Motion.release
                    }
                }
            }

            // Tab-drop affordance: two tab segments along the top edge when
            // Shift-dropping a window onto a scrolling column, in the target
            // and the accent, two roles that the theme keeps apart.
            Row {
                objectName: "tab-drop-indicator"
                visible: cell._tabDropTarget
                clip: true
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 2
                height: Math.max(2, Math.min(4, Math.round(cell.height * 0.12)))
                spacing: 2
                Rectangle {
                    width: Math.max(1, (parent.width - parent.spacing) / 2)
                    height: parent.height
                    radius: 1
                    color: Spectrum.target
                }
                Rectangle {
                    width: Math.max(1, (parent.width - parent.spacing) / 2)
                    height: parent.height
                    radius: 1
                    color: Appearance.accent
                }
            }

            // Label at expanded height: the app glyph, or the title's first
            // letter when no icon resolves. Over a live thumbnail, tuck it in a
            // small corner badge so the preview content stays clear.
            Rectangle {
                visible: cell._hasLiveFrame && (glyph.visible || fallbackLetter.visible)
                anchors.centerIn: glyph.visible ? glyph : fallbackLetter
                width: (glyph.visible ? glyph.width : fallbackLetter.implicitWidth) + 8
                height: (glyph.visible ? glyph.height : fallbackLetter.implicitHeight) + 6
                radius: 4
                color: Qt.alpha(Appearance.recess, 0.85)
            }
            ThemeIcon {
                id: glyph
                objectName: "miniature-cell-icon"

                x: cell._hasLiveFrame ? 6 : (parent.width - width) / 2
                y: cell._hasLiveFrame ? Math.max(6, parent.height - height - 6) : (parent.height - height) / 2
                width: 12
                height: 12
                visible: root.labels && cell.occupied && valid && source !== "" && cell.width >= 16 && cell.height >= 16
                source: cell._iconSource
                color: Appearance.text
            }
            TabularText {
                id: fallbackLetter
                x: cell._hasLiveFrame ? 6 : (parent.width - width) / 2
                y: cell._hasLiveFrame ? Math.max(6, parent.height - height - 6) : (parent.height - height) / 2
                visible: root.labels && cell.occupied && !glyph.visible && text !== "" && cell.width >= 12 && cell.height >= 12
                text: cell.title.length > 0 ? cell.title.charAt(0).toUpperCase() : ""
                font.pixelSize: Tokens.font_size_label_s
                opacity: 0.9
            }

            // Enter: scale 0.7 → 1 on the reveal curve.
            scale: 0.7
            Component.onCompleted: scale = 1
            Behavior on scale {
                NumberAnimation {
                    // Token, not a literal: the release path below is already
                    // reduced-motion aware and this enter was not, so a
                    // reduced-motion user still got the full scale-in.
                    duration: Motion.duration_reveal
                    easing: Motion.reveal
                }
            }

            // Geometry retargets from the current value (R6).
            Behavior on x {
                NumberAnimation {
                    duration: Motion.duration_release
                    easing: Motion.release
                }
            }
            Behavior on y {
                NumberAnimation {
                    duration: Motion.duration_release
                    easing: Motion.release
                }
            }
            Behavior on width {
                NumberAnimation {
                    duration: Motion.duration_release
                    easing: Motion.release
                }
            }
            Behavior on height {
                NumberAnimation {
                    duration: Motion.duration_release
                    easing: Motion.release
                }
            }

            // Release: fade out over release_long, then drop the row.
            opacity: retiring ? 0 : 1
            Behavior on opacity {
                SequentialAnimation {
                    NumberAnimation {
                        duration: Motion.duration_release_long
                        easing: Motion.release
                    }
                    ScriptAction {
                        script: {
                            if (cell.retiring)
                                root._purge(cell.cellId);
                        }
                    }
                }
            }

            HoverHandler {
                id: hover

                enabled: root.interactive && !cell.retiring
                cursorShape: Qt.PointingHandCursor
            }
            TapHandler {
                id: tap

                enabled: root.interactive && !cell.retiring
                acceptedButtons: Qt.LeftButton
                onPressedChanged: {
                    if (pressed)
                        root.pressedCellId = cell.cellId;
                    else if (root.pressedCellId === cell.cellId)
                        root.pressedCellId = "";
                }
                onTapped: root.cellClicked(cell.cellId)
                onDoubleTapped: root.cellDoubleClicked(cell.cellId)
            }
            TapHandler {
                enabled: root.interactive && !cell.retiring
                acceptedButtons: Qt.MiddleButton
                onTapped: root.cellFloatToggled(cell.cellId)
            }
            TapHandler {
                enabled: root.interactive && !cell.retiring
                acceptedButtons: Qt.RightButton
                onTapped: eventPoint => {
                    const p = cell.mapToItem(root, eventPoint.position.x, eventPoint.position.y);
                    root.contextMenuRequested(cell.cellId, p.x, p.y);
                }
            }
            // Drag onto another cell. The cell itself stays put; a 60 %
            // copy follows the pointer (the ghost below).
            DragHandler {
                id: drag

                enabled: root.interactive && !cell.retiring && cell.occupied
                target: null
                onActiveChanged: {
                    if (active) {
                        const p = cell.mapToItem(root, centroid.position.x, centroid.position.y);
                        root._updateDrag(cell.cellId, p.x, p.y, Boolean(centroid.modifiers & Qt.ShiftModifier));
                    } else if (root._dragId === cell.cellId) {
                        root._endDrag(enabled && root.interactive && !cell.retiring && cell.occupied);
                    }
                }
                onCentroidChanged: {
                    if (!active || root._dragId !== cell.cellId)
                        return;
                    const p = cell.mapToItem(root, centroid.position.x, centroid.position.y);
                    root._updateDrag(cell.cellId, p.x, p.y, Boolean(centroid.modifiers & Qt.ShiftModifier));
                }
                onCanceled: {
                    if (root._dragId === cell.cellId)
                        root._endDrag(false);
                }
            }
        }
    }

    // ─── Edges ──────────────────────────────────────────────────────────
    Repeater {
        model: edgeModel
        delegate: Rectangle {
            id: edge
            visible: !root.separatedCells

            required property int index
            required property string key
            required property string o
            required property real pos
            required property real start
            required property real end
            required property bool occupied
            required property string phase
            required property int delay

            readonly property bool _v: o === "v"
            // Hue at the edge's own position on the rail axis.
            readonly property color _hue: Spectrum.at(_v ? pos : (start + end) / 2)
            readonly property real _target: occupied ? 0.8 : 0.3

            // Clamped to the last pixel: `pos` is a fraction and a cell that
            // reaches the far side emits pos == 1, which rounds to exactly
            // root.width (or root.height) and would draw the 1 px edge
            // entirely OUTSIDE the item, so the map's right and bottom
            // boundaries simply went missing.
            x: _v ? Math.max(0, Math.min(root.width - 1, Math.round(pos * root.width))) : Math.round(start * root.width)
            y: _v ? Math.round(start * root.height) : Math.max(0, Math.min(root.height - 1, Math.round(pos * root.height)))
            width: _v ? 1 : Math.max(1, Math.round((end - start) * root.width))
            height: _v ? Math.max(1, Math.round((end - start) * root.height)) : 1
            color: _hue

            // Enter from 0; release to 0 and drop; retarget in between.
            opacity: 0
            Component.onCompleted: opacity = Qt.binding(() => edge.phase === "release" ? 0 : edge._target)
            Behavior on opacity {
                SequentialAnimation {
                    PauseAnimation {
                        duration: edge.phase === "enter" ? edge.delay : 0
                    }
                    NumberAnimation {
                        duration: edge.phase === "release" ? (Motion.reducedMotion ? Motion.duration_release : Motion.duration_release_long) : Motion.duration_reveal
                        easing: edge.phase === "release" ? Motion.release : Motion.reveal
                    }
                    ScriptAction {
                        script: {
                            if (edge.phase === "release")
                                root._edgeReleased(edge.key);
                            else if (edge.phase === "enter")
                                root._edgeEntered(edge.key);
                        }
                    }
                }
            }

            Behavior on x {
                NumberAnimation {
                    duration: Motion.duration_release
                    easing: Motion.release
                }
            }
            Behavior on y {
                NumberAnimation {
                    duration: Motion.duration_release
                    easing: Motion.release
                }
            }
            Behavior on width {
                NumberAnimation {
                    duration: Motion.duration_release
                    easing: Motion.release
                }
            }
            Behavior on height {
                NumberAnimation {
                    duration: Motion.duration_release
                    easing: Motion.release
                }
            }
        }
    }

    // Scrolling: the viewport lens, a text-colored edge at 70 %.
    Rectangle {
        objectName: "viewport-lens"
        visible: root.showLens && root._scrolling && root._lens !== null
        x: root._lens ? (Number(root._lens.x) || 0) * root.width : 0
        width: root._lens ? (Number(root._lens.w) || 0) * root.width : 0
        y: root._lens ? (Number(root._lens.y) || 0) * root.height : 0
        height: root._lens ? Number(root._lens.h ?? 1) * root.height : root.height
        radius: root.cellRadius
        color: "transparent"
        border.width: 1
        border.color: Appearance.text
        opacity: 0.7

        Behavior on x {
            NumberAnimation {
                duration: Motion.duration_release
                easing: Motion.release
            }
        }
        Behavior on width {
            NumberAnimation {
                duration: Motion.duration_release
                easing: Motion.release
            }
        }
    }

    // Bounded overflow markers. The bar caption reports the full count.
    Repeater {
        model: root._scrolling ? Math.min(3, root._overflowLeft) : 0
        delegate: Rectangle {
            required property int index
            x: root.vertical ? 1 : 1 + index * 2
            y: root.vertical ? 1 + index * 2 : 1
            width: root.vertical ? root.width - 2 : 1
            height: root.vertical ? 1 : root.height - 2
            color: Appearance.at(root._gutterT(index, -1))
        }
    }
    Repeater {
        model: root._scrolling ? Math.min(3, root._overflowRight) : 0
        delegate: Rectangle {
            required property int index
            x: root.vertical ? 1 : root.width - 2 - (Math.min(3, root._overflowRight) - 1 - index) * 2
            y: root.vertical ? root.height - 2 - (Math.min(3, root._overflowRight) - 1 - index) * 2 : 1
            width: root.vertical ? root.width - 2 : 1
            height: root.vertical ? 1 : root.height - 2
            color: Appearance.at(root._gutterT(index, 1))
        }
    }

    // The drag ghost: a 60 % copy of the dragged cell in its hue, under
    // the pointer. Follows 1:1, no easing.
    Rectangle {
        id: ghost

        readonly property int _at: root._dragId !== "" ? root._indexOf(root._dragId) : -1
        readonly property var _row: _at >= 0 ? cellModel.get(_at) : null
        readonly property color _hue: Spectrum.at(_row ? _row.t : 0)

        visible: _row !== null && root.showDragGhost
        width: _row ? _row.cw * root.width : 0
        height: _row ? _row.ch * root.height : 0
        x: root._dragX - width / 2
        y: root._dragY - height / 2
        radius: root.cellRadius
        color: Qt.rgba(_hue.r, _hue.g, _hue.b, 0.55)
        border.width: root.dropAsTab ? 2 : 1
        border.color: root.dropAsTab ? Appearance.accent : _hue
        opacity: 0.6
        z: 10
    }
}
