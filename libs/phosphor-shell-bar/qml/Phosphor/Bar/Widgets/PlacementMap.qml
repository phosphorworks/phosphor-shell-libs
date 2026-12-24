// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.Bar.PlacementMap, the layout chip: a small picture of the windows on
// the current workspace. The picture shows the mode, so there is no label. The
// tooltip and the accessible name have the workspace and the mode.
//
// A click opens the large map in the pane of the bar (`expandRequested(menu)`),
// and a press of the right button opens the pane on its menu. `expanded` mirrors
// the pane. The wheel moves the strip of a scrolling screen, and with Ctrl it
// changes the workspace. Arrow keys, Home and End step the selected cell, and
// Enter activates it.
//
// The picture is also the compositor's DROP PROXY: whenever its screen rect or
// the cells change, the bar registers the rect and one rect per cell with the
// daemon (coalesced to one call per turn), so a window dragged onto the picture
// lands in the real zone, tile slot, or scrolling column (with Shift creating a
// tab). Withdrawn when the widget goes.

import QtQuick
import Phosphor.Design as Design
import Phosphor.Shell as Shell
import Phosphor.Theme
import Phosphor.Widgets
import "DropProxyGeometry.js" as DropProxy

BarWidget {
    id: root

    // The bar's screen name, bound by the slot that mounts this widget.
    property string screenName: ""
    property var map: root.screenName.length > 0 ? Shell.PlacementMap.forScreen(root.screenName) : null
    // The widget is part of a picture of the bar. It then registers no drop area, because the map of
    // a screen has one, which is the one of the real bar. The host sets it right after it makes the widget.
    property bool preview: false
    // True while the bar shows the expanded map pane for this widget.
    property bool expanded: false
    // Any cell on this screen demands attention: the rail thickens over
    // this chip.
    readonly property bool urgent: root.map ? root.map.urgent : false
    property int _mapRevision: 0
    readonly property var cells: {
        void root._mapRevision;
        return root.map && root.map.cells ? root.map.cells : [];
    }
    property string selectedId: ""
    readonly property int selectedIndex: selectedId !== "" ? cells.findIndex(c => c && String(c.id) === selectedId) : -1
    readonly property var selectedCell: selectedIndex >= 0 ? cells[selectedIndex] : null

    signal expandRequested(bool menu)
    signal activated
    signal cellActivated(string id)

    property WorkspaceFacts facts: WorkspaceFacts {
        screenName: root.screenName
    }
    // The windows in the cells of the layout, then the windows that float. The keys
    // go through all the cells, so the picture has them all then, and only them.
    readonly property var picture: {
        const shown = root.cells.filter(cell => cell && (root.visualFocus || cell.occupied !== false));
        const floating = root.visualFocus && shown.length > 0 ? [] : root._floating();
        return shown.concat(shown.length > 0 ? floating : floating.map(root._onScreen)).map(cell => ({
                    "x": cell.x,
                    "y": cell.y,
                    "w": cell.w,
                    "h": cell.h,
                    "focused": cell.focused === true,
                    "floating": cell.floating === true,
                    "selected": root.visualFocus && String(cell.id) === root.selectedId
                }));
    }
    // With only windows that float, the picture has the outline of the screen, and the windows are
    // inside it.
    readonly property bool _outlined: picture.every(cell => cell.floating)
    // Puts a window inside the outline. A small window is still large enough to see.
    function _onScreen(window: var): var {
        const inset = (size, at, length, least) => {
            const inner = size - 4;
            const long = Math.min(inner, Math.max(least, length * inner));
            return [(2 + Math.min(inner - long, at * inner)) / size, long / size];
        };
        const [x, w] = inset(28, window.x, window.w, 8);
        const [y, h] = inset(18, window.y, window.h, 6);
        return Object.assign({}, window, {
            "x": x,
            "y": y,
            "w": w,
            "h": h
        });
    }
    // The windows that no cell has, as parts of the work area. A tiling or a
    // scrolling layout can have windows off the screen, so only its windows that
    // are marked as floating count. While no cell has a window yet, all of them
    // count. The focused window is the last one, on top.
    function _floating(): var {
        const area = root.map?.workArea;
        const width = area && area.width > 0 ? area.width : root.Screen.width;
        const height = area && area.height > 0 ? area.height : root.Screen.height;
        const left = root.Screen.virtualX + (area ? area.x : 0);
        const top = root.Screen.virtualY + (area ? area.y : 0);
        // A zone can have more windows than the one that its cell names. An entry with no size is a
        // window in no zone.
        const placed = (root.cells.length > 0 ? root.cells.concat(Array.from(root.map?.windows ?? []).filter(entry => entry.w > 0)) : []).map(entry => String(entry?.windowId ?? "")).filter(id => id !== "");
        const isPlaced = id => placed.some(cell => cell === id || cell.endsWith("|" + id));
        const strict = placed.length > 0 && ["tiling", "scrolling", "custom"].includes(root.mode);
        const out = [];
        for (const window of facts.rows[facts.current]?.windows ?? []) {
            if (window.minimized === true || !(window.frameWidth > 0) || !(window.frameHeight > 0))
                continue;
            if (window.output && root.screenName !== "" && window.output !== root.screenName)
                continue;
            if (strict && window.floating !== true || isPlaced(String(window.stableId ?? "")))
                continue;
            const x = Math.max(0, (window.frameX - left) / width);
            const y = Math.max(0, (window.frameY - top) / height);
            const w = Math.min(1, (window.frameX + window.frameWidth - left) / width) - x;
            const h = Math.min(1, (window.frameY + window.frameHeight - top) / height) - y;
            if (w > 0 && h > 0)
                out.push({
                    "x": x,
                    "y": y,
                    "w": w,
                    "h": h,
                    "focused": window.focused === true,
                    "floating": true
                });
        }
        return out.sort((a, b) => Number(a.focused) - Number(b.focused));
    }
    // The mode that the dots tell too. With no mode at all, nothing places the
    // windows.
    readonly property string mode: facts.rows[facts.current]?.kind || facts.kindOf(root.map ? root.map.mode : -1) || "off"
    readonly property string description: {
        const row = facts.rows[facts.current];
        const mode = facts.modeName(root.mode);
        const parts = [qsTr("Workspace %1").arg(row ? row.number : root.map ? root.map.currentDesktop + 1 : 1), row ? row.name : "", mode];
        const offscreen = root.map ? root.map.overflowLeft + root.map.overflowRight : 0;
        if (offscreen > 0)
            parts.push(qsTr("%n window(s) off the screen", "", offscreen));
        return parts.filter(part => part !== "").join(", ");
    }

    available: root.map !== null
    contentWidth: chip.implicitWidth
    contentHeight: chip.implicitHeight
    activeFocusOnTab: root.enabled

    function select(index) {
        if (!cells.length) {
            selectedId = "";
            return;
        }
        const i = Math.max(0, Math.min(cells.length - 1, index));
        selectedId = String(cells[i].id);
    }

    function openSelection() {
        if (!selectedCell || !root.map)
            return;
        if (typeof root.map.activate === "function")
            root.map.activate(selectedId);
        else if (selectedCell.windowId && typeof root.map.activateNavigationWindow === "function")
            root.map.activateNavigationWindow(selectedCell.windowId);
        root.cellActivated(selectedId);
    }

    function reconcile() {
        // Compute against cells directly rather than reading the selectedIndex
        // binding, which still holds default 0 during early construction.
        const current = selectedId !== "" ? cells.findIndex(c => String(c.id) === selectedId) : -1;
        if (current < 0)
            select(Math.max(0, cells.findIndex(c => c.focused)));
        else
            select(current);
    }

    onCellsChanged: reconcile()
    onActiveFocusChanged: {
        if (activeFocus && selectedIndex < 0)
            reconcile();
    }

    Keys.onPressed: event => {
        switch (event.key) {
        case Qt.Key_Left:
        case Qt.Key_Up:
            select(selectedIndex - 1);
            break;
        case Qt.Key_Right:
        case Qt.Key_Down:
            select(selectedIndex + 1);
            break;
        case Qt.Key_Home:
            select(0);
            break;
        case Qt.Key_End:
            select(cells.length - 1);
            break;
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (!event.isAutoRepeat)
                openSelection();
            break;
        default:
            return;
        }
        event.accepted = true;
    }
    // The visual focus of the chip: the focus ring and the cell cursor. A
    // click does not give the chip focus (an Item has no focus policy), so
    // its focus comes from Tab or from a program. An Item cannot read the
    // reason of its focus, as a Control can: focus that a program gives
    // also shows the ring.
    readonly property bool visualFocus: activeFocus

    Accessible.role: Accessible.Button
    Accessible.name: {
        if (root.activeFocus && root.selectedCell) {
            const label = String(root.selectedCell.label || root.selectedCell.id || "");
            const title = String(root.selectedCell.title || "");
            const cellName = title !== "" ? qsTr("%1, %2", "placement cell: zone label, window title").arg(label).arg(title) : label;
            if (cellName !== "")
                return qsTr("Window map, %1").arg(cellName);
        }
        return qsTr("Window map, %1").arg(root.description);
    }
    Accessible.onPressAction: root.expandRequested(false)

    Design.BarChip {
        id: chip

        anchors.fill: parent
        // The widget has the focus, because its keys move through the cells.
        focusPolicy: Qt.NoFocus
        Accessible.ignored: true
        active: root.expanded
        alert: root.urgent
        onClicked: root.expandRequested(false)

        Design.LayoutPreview {
            id: mini

            objectName: "placement-picture"
            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            width: 28
            height: 18
            clip: true
            windowColor: chip.ink
            windows: root.picture

            onWindowsChanged: proxy.restart()

            // A workspace with no window is an empty screen. Windows that float are on a screen.
            Rectangle {
                objectName: "placement-empty"
                anchors.fill: parent
                anchors.margins: 1
                visible: root._outlined
                radius: 2
                color: "transparent"
                border.width: Design.Metrics.lineWidth
                border.color: chip.ink
            }
        }
    }
    FocusRing {
        objectName: "placement-focus-ring"
        control: root
        controlRadius: Design.Metrics.radiusControl
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: root.expandRequested(true)
    }
    BarTip {
        parent: chip
        shown: chip.hovered && !root.expanded
        text: root.description
    }

    // Drop proxy: re-registered whenever the window rect of the picture, the
    // placement of the bar or the cells change, one daemon call per event-loop
    // turn. The bar window spans the screen, so mapping the picture into the
    // window gives screen-local coordinates on top or bottom edges.
    Timer {
        id: proxy

        interval: 0
        repeat: false
        onTriggered: root._registerProxy()
    }

    Connections {
        target: root.map

        function onChanged() {
            root._mapRevision += 1;
            proxy.restart();
            root.reconcile();
        }
    }
    Connections {
        target: root.Window.window

        function onWidthChanged() {
            proxy.restart();
        }
        function onHeightChanged() {
            proxy.restart();
        }
    }
    Connections {
        target: Appearance

        function onBottomChanged() {
            proxy.restart();
        }
        function onBarInsetChanged() {
            proxy.restart();
        }
        function onBarOffsetChanged() {
            proxy.restart();
        }
    }
    // Registration is per map, so a re-home has to withdraw from the OLD one
    // before registering on the new. Without this the previous screen's map
    // keeps a live proxy pointing at a rect this widget no longer occupies,
    // and a real drag over it commits to a stale cell.
    property var _registeredMap: null
    onMapChanged: {
        if (!root.preview && root._registeredMap && root._registeredMap !== root.map && typeof root._registeredMap.unregisterDropProxy === "function")
            root._registeredMap.unregisterDropProxy();
        root._registeredMap = root.map;
        proxy.restart();
        root.reconcile();
    }
    onXChanged: proxy.restart()
    onHeightChanged: proxy.restart()
    onYChanged: proxy.restart()
    Window.onWindowChanged: proxy.restart()
    onVisibleChanged: proxy.restart()
    Component.onCompleted: {
        root._registeredMap = root.map;
        proxy.restart();
        root.reconcile();
    }
    Component.onDestruction: {
        if (!root.preview && root._registeredMap && typeof root._registeredMap.unregisterDropProxy === "function")
            root._registeredMap.unregisterDropProxy();
    }

    function _registerProxy() {
        if (!root.map || root.preview)
            return;
        if (!root.visible || !root.Window.window || mini.width <= 0 || mini.height <= 0) {
            if (typeof root.map.unregisterDropProxy === "function")
                root.map.unregisterDropProxy();
            return;
        }
        const p = mini.mapToItem(null, 0, 0);
        const rect = Qt.rect(Math.round(p.x), Math.round(p.y), Math.round(mini.width), Math.round(mini.height));
        if (rect.width <= 0 || rect.height <= 0) {
            if (typeof root.map.unregisterDropProxy === "function")
                root.map.unregisterDropProxy();
            return;
        }
        if (typeof root.map.registerDropProxy === "function")
            root.map.registerDropProxy(rect, DropProxy.cellRects(rect, root.map.cells));
    }

    // A vertical delta of exactly 0 is a horizontal wheel or a touchpad
    // scroll-phase event, not a downward notch. Both handlers key off the
    // sign of y, so without this guard those events step the strip and the
    // desktop the wrong way for a gesture that asked for neither.
    WheelHandler {
        acceptedModifiers: Qt.NoModifier
        onWheel: event => {
            if (root.map && event.angleDelta.y !== 0)
                root.map.scrollView(event.angleDelta.y > 0 ? -1 : 1);
        }
    }
    WheelHandler {
        acceptedModifiers: Qt.ControlModifier
        onWheel: event => {
            if (!root.map || event.angleDelta.y === 0)
                return;
            const next = root.map.currentDesktop + (event.angleDelta.y > 0 ? -1 : 1);
            if (next >= 0 && next < root.map.desktopCount)
                root.map.switchDesktop(next);
        }
    }
}
