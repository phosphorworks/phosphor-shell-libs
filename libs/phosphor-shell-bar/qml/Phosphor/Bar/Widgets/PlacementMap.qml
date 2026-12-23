// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.Bar.PlacementMap, the live map of the placement engine.
//
// Replaces the workspace pager. Draws an aspect-true miniature of this
// screen's placement geometry (zones, tile rects, or the scrolling strip)
// through Phosphor.Shell.PlacementMap.
//
// Pointer gestures activate, drag-move, float, pan, or switch desktops.
// Arrow keys, Home, and End step cell selection. Enter activates the
// selected cell. Every gesture routes through the model.
//
// The miniature is also the compositor's DROP PROXY: whenever
// its screen rect or the cells change, the bar registers the rect and one
// rect per cell with the daemon (coalesced to one call per turn), so a
// window dragged onto the miniature lands in the real zone, tile slot, or
// scrolling column (with Shift creating a tab). Withdrawn when the widget
// goes.
//
// Long-press, or a right-click, asks the bar for the EXPANDED map (the
// bar's pane): `expandRequested(menu)`, with `menu` true when
// the pane should open on its menu section. `expanded` mirrors the pane.
//
// The map draws whatever mode the screen is in right now; the shape IS
// the mode, so there is no label.

import QtQuick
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

    readonly property int restHeight: Math.min(29, Appearance.barHeight - 20)
    readonly property int hoverHeight: root.restHeight
    readonly property real _aspect: root.map && root.map.aspect > 0 ? root.map.aspect : 16 / 9
    readonly property int _mapH: hover.hovered || root.expanded || root.activeFocus ? root.hoverHeight : root.restHeight
    readonly property int _mapW: Math.round(root._mapH * 66 / 29)

    available: root.map !== null
    contentWidth: root._mapW + 13 + caption.width + 20
    contentHeight: Appearance.barHeight - 12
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
        case Qt.Key_Shift:
            if (mini._dragId !== "") {
                mini.setDragShift(true);
                break;
            }
            return;
        case Qt.Key_Escape:
            if (mini._dragId !== "") {
                mini.cancelDrag();
                break;
            }
            return;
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
    Keys.onReleased: event => {
        if (event.key === Qt.Key_Shift && mini._dragId !== "") {
            mini.setDragShift(false);
            event.accepted = true;
        }
    }

    // The visual focus of the chip: the focus ring and the cell cursor. A
    // click does not give the chip focus (an Item has no focus policy), so
    // its focus comes from Tab or from a program. An Item cannot read the
    // reason of its focus, as a Control can: focus that a program gives
    // also shows the ring.
    readonly property bool visualFocus: activeFocus

    Rectangle {
        anchors.fill: parent
        radius: Appearance.compact ? 6 : 8
        color: Appearance.recess
        z: -1
        FocusRing {
            objectName: "placement-focus-ring"
            control: root
            controlRadius: parent.radius
        }
    }

    Accessible.role: Accessible.PageTabList
    Accessible.name: {
        if (root.activeFocus && root.selectedCell) {
            const label = String(root.selectedCell.label || root.selectedCell.id || "");
            const title = String(root.selectedCell.title || "");
            const cellName = title !== "" ? qsTr("%1, %2", "placement cell: zone label, window title").arg(label).arg(title) : label;
            if (cellName !== "")
                return qsTr("Placement map, %1").arg(cellName);
        }
        return qsTr("Placement map");
    }
    Accessible.onPressAction: root.openSelection()

    HoverHandler {
        id: hover

        cursorShape: Qt.PointingHandCursor
    }

    // Long-press anywhere on the chip: the expanded pane.
    TapHandler {
        acceptedButtons: Qt.LeftButton
        onLongPressed: root.expandRequested(false)
    }

    PlacementMiniature {
        id: mini

        anchors.left: parent.left
        anchors.leftMargin: 10
        // Grows out of the band, never into the exclusive zone.
        anchors.top: parent.top
        anchors.topMargin: (root.contentHeight - root._mapH) / 2
        width: root._mapW
        height: root._mapH
        model: root.map
        interactive: true
        ground: Appearance.recess
        selectedCellId: root.visualFocus ? root.selectedId : ""
        onCellClicked: id => {
            root.expandRequested(false);
        }
        onCellMoved: (fromId, toId) => {
            if (root.map)
                root.map.moveCell(fromId, toId);
        }
        onCellTabbed: (fromId, toId) => {
            if (root.map && typeof root.map.tabCell === "function")
                root.map.tabCell(fromId, toId);
        }
        onCellFloatToggled: id => {
            if (root.map)
                root.map.toggleFloat(id);
        }
        onContextMenuRequested: root.expandRequested(true)

        Behavior on height {
            NumberAnimation {
                duration: hover.hovered ? Motion.duration_enter_content : Motion.duration_release
                easing: hover.hovered ? Motion.reveal : Motion.release
            }
        }

        // Lens drag: on a scrolling screen a press-and-drag over
        // the miniature pans the real strip 1:1 in strip space, a map
        // pixel being stripExtentPx / map width strip pixels. Deltas are
        // accumulated and flushed once per frame so a fast drag is one
        // daemon call per frame rather than one per pointer event. A
        // cell's own drag handler takes the press first, so this runs
        // on the band between and around cells.
        DragHandler {
            id: lensDrag

            property real sent: 0
            property real pendingPx: 0

            enabled: root.map !== null && root.map.mode === 2 && root.map.stripExtentPx > 0
            target: null
            xAxis.enabled: !mini.vertical
            yAxis.enabled: mini.vertical

            function flush() {
                const px = Math.round(pendingPx);
                if (px !== 0 && root.map)
                    root.map.scrollViewByPx(px);
                // Keep the sub-pixel remainder so a slow drag still adds up.
                pendingPx -= px;
            }

            onActiveChanged: {
                if (active) {
                    sent = 0;
                } else {
                    flush();
                }
                pendingPx = 0;
            }
            onActiveTranslationChanged: {
                const extent = mini.vertical ? mini.height : mini.width;
                if (!active || extent <= 0)
                    return;
                const position = mini.vertical ? activeTranslation.y : activeTranslation.x;
                const delta = position - sent;
                sent = position;
                pendingPx += delta * root.map.stripExtentPx / extent;
            }
        }

        FrameAnimation {
            running: lensDrag.active && Math.abs(lensDrag.pendingPx) >= 1
            onTriggered: lensDrag.flush()
        }

        // Drop proxy: re-registered whenever the miniature's window rect,
        // bar placement, or cells change, one daemon call per event-loop turn.
        // The bar window spans the screen, so mapping the miniature into the
        // window gives screen-local coordinates on top or bottom edges.
        onXChanged: proxy.restart()
        onYChanged: proxy.restart()
        onWidthChanged: proxy.restart()
        onHeightChanged: proxy.restart()
    }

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

    Column {
        id: caption
        x: root._mapW + 23
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(workspaceLabel.implicitWidth, modeLabel.implicitWidth)
        spacing: 2
        Text {
            id: workspaceLabel
            text: Shell.Workspaces.activeName || qsTr("Workspace %1").arg(root.map ? root.map.currentDesktop + 1 : 1)
            color: Appearance.text
            font.family: Tokens.font_family_ui
            font.pixelSize: Math.round((Appearance.compact ? 9 : 10) * Appearance.textScale)
        }
        Text {
            id: modeLabel
            readonly property int offscreen: root.map ? root.map.overflowLeft + root.map.overflowRight : 0
            text: root.map && root.map.mode === 2 ? qsTr("Scrolling") + (offscreen > 0 ? "  +" + offscreen : "") : root.map && root.map.mode === 1 ? qsTr("Tiling") : root.map && root.map.mode === 0 ? qsTr("Snapping") : qsTr("Placement off")
            color: Appearance.muted
            font.family: Tokens.font_family_ui
            font.pixelSize: Math.round((Appearance.compact ? 9 : 10) * Appearance.textScale)
        }
        TapHandler {}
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
