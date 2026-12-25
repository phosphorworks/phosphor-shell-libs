// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

// The stage: the desktop becomes smaller, and the workspaces are at its side.
//
// The windows in the middle are the ones of the current workspace, with their live pictures. A press selects a
// window, and Enter or a double-click opens it. The arrow keys, Home and End move the selection. A press on an
// empty zone puts the selected window there. In the scrolling mode the strip is wider than the screen, and the
// bar below it shows the part in view. The cards below the screen are the windows that have no place on it, for
// example the minimized ones, the ones in no zone, and each window with placement off.
//
// A drag moves a window: to a zone, to the place of another window, with Shift into the tabs of a column, or to
// a workspace. In a strip, a drag to another column moves the whole column, also when it starts on a tab. Escape ends
// the drag, and then the stage. A press on the ground also closes the stage.
//
// The other button of the mouse, a long press of a finger and the Menu key open the menu of a window, which moves
// it with no drag.
//
// A Control, not a FocusScope: the focus reason tells Tab from a click.
Control {
    id: root
    property var workspaces: null
    property var mapFor: null
    property var surfaceEffects: null
    property string screenName: ""
    // The list of the apps, which tells the icon of each window.
    property QtObject appsModel: typeof AppRegistry !== "undefined" ? AppRegistry : null
    property bool open: false
    readonly property string activeScreenName: root.screenName !== "" ? root.screenName : (root.map && root.map.screenName ? String(root.map.screenName) : "")
    readonly property bool fullScreen: true
    readonly property int desktopCount: workspaces ? workspaces.count : 0
    readonly property int currentDesktop: workspaces ? workspaces.activeIndex - 1 : 0
    readonly property var map: mapFor ? mapFor(currentDesktop) : null
    readonly property var windows: places.windows
    property string selectedId: ""
    readonly property int selectedIndex: windows.findIndex(w => w.windowId === selectedId)
    readonly property var selectedWindow: selectedIndex >= 0 ? windows[selectedIndex] : null
    readonly property bool scrolling: places.scrolling
    // The windows of the cards below the screen: the ones that the picture cannot show. The strip shows the others,
    // so they have no second list.
    readonly property var cardWindows: windows.filter(window => !places.hasPlace(window))
    // A change of a window does not make its card again, so a drag of the card goes on.
    onCardWindowsChanged: places.sync(cardKeys, cardWindows.map(window => String(window.windowId)))
    // An empty zone takes the selected window. It cannot show a minimized one.
    readonly property bool canPlace: map !== null && map.mode === 0 && selectedWindow !== null && selectedWindow.minimized !== true

    // The window of the drag, and the position of the pointer.
    property string dragWindowId: ""
    property real dragX: 0
    property real dragY: 0
    property bool _dragShift: false
    // The window that the place of the drag shows. A tab of it can be the window of the drag.
    property string _dragFront: ""
    // The handler or the card that has the drag.
    property QtObject _dragSource: null
    readonly property bool draggingWindow: dragWindowId !== ""
    readonly property var dragWindow: draggingWindow ? windows.find(w => w.windowId === dragWindowId) ?? null : null
    readonly property int dropDesktopIndex: {
        const index = draggingWindow ? desktopAtPoint(dragX, dragY) : -1;
        return index !== currentDesktop ? index : -1;
    }
    // The target of the drag on the screen, as WindowPlaces.dropAt() gives it.
    readonly property var dropTarget: draggingWindow ? stageScreen.targetAt(dragWindowId, root.mapToItem(stageScreen, dragX, dragY), _dragShift) : ({
            "kind": "",
            "id": ""
        })

    readonly property real sideWidth: 140
    readonly property rect barRect: Qt.rect(Appearance.barInset, Appearance.bottom ? height - Appearance.barOffset - Appearance.barHeight : Appearance.barOffset, width - Appearance.barInset * 2, Appearance.barHeight)
    // The part of the screen beside the bar.
    readonly property rect area: {
        const bar = Appearance.barOffset + Appearance.barHeight;
        return Qt.rect(0, Appearance.bottom ? 0 : bar, width, Math.max(0, height - bar));
    }
    // The parts around the screen get their space first. The screen has the shape of the real one. A wide screen
    // keeps its width when the height is too small for that shape.
    readonly property rect previewRect: {
        const margin = Design.Metrics.pageMargin;
        const left = margin + (side.visible ? sideWidth + margin : 0);
        const below = Design.Metrics.gapSection + footer.height + (windowList.visible ? windowList.cardHeight + Design.Metrics.gap : 0);
        const aspect = map && map.aspect > 0 ? map.aspect : 1.6;
        const room = Math.max(100, width - left - margin);
        const high = Math.max(100, Math.min(area.height - 2 * margin - below, room / aspect));
        const wide = aspect < 1 ? Math.min(room, high * aspect) : room;
        return Qt.rect(Math.round(left + (room - wide) / 2), Math.round(area.y + (area.height - high - below) / 2), Math.round(wide), Math.round(high));
    }
    signal closeRequested
    signal released
    property real progress: 0
    // See Design.Theme.disabledOpacity().
    readonly property bool dimsContent: !open
    Behavior on progress {
        NumberAnimation {
            duration: Motion.reducedMotion ? 0 : 260
            easing.type: Easing.OutCubic
        }
    }
    visible: open || progress > 0
    enabled: open
    focus: true
    // The windows are one Tab stop: Tab and Backtab come back to them.
    focusPolicy: Qt.TabFocus
    // The Tab stop is a list of windows for a screen reader. The description
    // tells the title and the state of the selected window.
    Accessible.role: Accessible.List
    Accessible.name: qsTr("Windows")
    Accessible.description: selectedWindow ? [places.titleOf(selectedWindow), places.describe(selectedWindow)].filter(part => part !== "").join(", ") : ""
    opacity: progress
    onOpenChanged: {
        progress = open ? 1 : 0;
        _keyCursor = false;
        if (open) {
            _show();
        } else {
            mapReveal.stop();
            cancelWindowDrag();
            menu.shown = false;
            release.restart();
        }
    }
    onBarRectChanged: Qt.callLater(refreshSurface)
    onWidthChanged: Qt.callLater(refreshSurface)
    onHeightChanged: Qt.callLater(refreshSurface)
    onSurfaceEffectsChanged: Qt.callLater(refreshSurface)
    Window.onWindowChanged: Qt.callLater(refreshSurface)
    Component.onCompleted: {
        reconcile();
        refreshSurface();
        if (open) {
            progress = 1;
            _show();
        }
    }
    onWindowsChanged: {
        if (draggingWindow && !windows.some(w => w.windowId === dragWindowId))
            cancelWindowDrag();
        if (menu.shown && !windows.some(w => w.windowId === menu.windowId))
            menu.close();
        reconcile();
    }
    onSelectedIndexChanged: {
        Qt.callLater(revealSelection);
        // The strip moves only after the time of a double-click. Before that, the
        // second click could hit a different window.
        if (_clickInMap)
            mapReveal.restart();
        else {
            mapReveal.stop();
            Qt.callLater(revealMapSelection);
        }
    }
    // The window and the time of the last click on the screen.
    property var _lastClick: ({
            "id": "",
            "at": 0
        })
    property bool _clickInMap: false
    Timer {
        id: mapReveal
        interval: Application.styleHints.mouseDoubleClickInterval
        // The strip does not move under a button that is down.
        onTriggered: {
            if (stageScreen.held)
                restart();
            else
                root.revealMapSelection();
        }
    }
    // A new map gives new windows, and onWindowsChanged checks the
    // selection then. A check here ran while the overview was made, before
    // the windows had a value.
    onMapChanged: {
        _leaveMap();
    }
    // The map of the current workspace is one object, so a switch does not change it.
    onCurrentDesktopChanged: {
        _leaveMap();
        if (open)
            Qt.callLater(() => side.show(root.currentDesktop));
    }
    Timer {
        id: release
        interval: Motion.reducedMotion ? 0 : 270
        onTriggered: root.released()
    }
    // The parts get their sizes while the stage opens. They move with a spring only after that.
    property bool _settled: false
    Timer {
        id: settle
        interval: 270
        onTriggered: root._settled = true
    }
    function _show() {
        map?.clearModeFault?.();
        _settled = false;
        settle.restart();
        if (map && typeof map.refreshGeometry === "function")
            map.refreshGeometry();
        stageScreen.followScreen();
        // The cards get their places first.
        Qt.callLater(() => side.show(root.currentDesktop));
        forceActiveFocus();
    }
    function _leaveMap() {
        mapReveal.stop();
        cancelWindowDrag();
        if (menu.shown)
            menu.close();
        stageScreen.followScreen();
    }
    function refreshSurface() {
        if (surfaceEffects)
            surfaceEffects.setOverviewRegions(root, barRect, Qt.rect(0, 0, 0, 0), [], Appearance.radius);
    }
    function reconcile() {
        // The window of the cursor went. While the overview has the focus,
        // the cursor goes to the next selection with its ring.
        // selectedIndex still has its old value when the windows change.
        const index = windows.findIndex(w => w.windowId === selectedId);
        if (index < 0 && !activeFocus)
            _keyCursor = false;
        select(index < 0 ? Math.max(0, windows.findIndex(w => w.focused)) : index);
    }
    // True when the keyboard put the cursor on the selection: Tab or Backtab
    // back to the overview, or an arrow key, Home or End. Then it has the
    // focus ring. A click, the first selection, a new opening and the loss of
    // focus make it a selection with no ring. The window cards are one
    // Tab stop: they take no focus, and the ring shows only while the
    // overview itself has the focus. Tab to another control hides it.
    property bool _keyCursor: false
    readonly property bool _cursorShown: _keyCursor && Window.activeFocusItem === root
    onActiveFocusChanged: {
        if (!activeFocus)
            _keyCursor = false;
    }
    // The menu closes when the window loses the focus, for example to a password prompt. Then no item has the
    // focus when the window gets it back.
    Window.onActiveChanged: if (Window.active)
        Qt.callLater(_takeFocus)
    function _takeFocus() {
        if (!open || !Window.active)
            return;
        for (let item = parent; item; item = item.parent) {
            if (item === Window.activeFocusItem)
                forceActiveFocus();
        }
    }
    onVisualFocusChanged: {
        if (visualFocus)
            _keyCursor = true;
    }
    function _moveByKey(index) {
        _keyCursor = true;
        select(index);
        // The list can be at a different part of the cards.
        Qt.callLater(revealSelection);
    }
    function revealSelection() {
        const card = cardWindows.findIndex(w => w.windowId === selectedId);
        if (windowList.visible && card >= 0 && card < windowList.count)
            windowList.positionViewAtIndex(card, ListView.Contain);
    }
    // The scrolling engine's lens is the desktop viewport. Selecting a card
    // outside it must pan that lens and reveal the card in the overview list.
    // Otherwise the selection points at a window the viewport cannot show.
    function revealMapSelection() {
        // The strip does not move behind a closed overview or under a drag.
        if (!open || draggingWindow || !scrolling || !map || selectedIndex < 0)
            return;
        stageScreen.reveal(selectedId);
        if (typeof map.scrollViewByPx !== "function")
            return;
        const lens = map.lens || {};
        const extent = Number(map.stripExtentPx || 0);
        const position = Number(selectedWindow ? selectedWindow.stripT : NaN);
        const start = lens.vertical ? Number(lens.y || 0) : Number(lens.x || 0);
        const size = lens.vertical ? Number(lens.h || 0) : Number(lens.w || 0);
        if (!(extent > 0 && size > 0 && position >= 0))
            return;
        const windowSize = lens.vertical ? Number(selectedWindow.h || 0) * size : Number(selectedWindow.w || 0) * size;
        const end = position + Math.max(0, windowSize);
        if (position >= start && end <= start + size)
            return;
        const target = Math.max(0, Math.min(1 - size, position - size * 0.5));
        const delta = Math.round((target - start) * extent);
        if (delta !== 0)
            map.scrollViewByPx(delta);
    }
    function select(index) {
        if (!windows.length) {
            selectedId = "";
            return;
        }
        const i = Math.max(0, Math.min(windows.length - 1, index));
        selectedId = windows[i].windowId;
    }
    function openSelected() {
        // The placement engine moves the strip to the window that opens.
        mapReveal.stop();
        if (map && selectedWindow)
            map.activateNavigationWindow(selectedId);
        closeRequested();
    }
    // A click on a window of the screen selects it, and a second one opens it. The second click of the mouse
    // and of a finger can be on a window that came there after the first one, so the window must be the same.
    function _clickWindow(windowId) {
        const now = Date.now();
        const again = windowId === _lastClick.id && now - _lastClick.at <= mapReveal.interval;
        _lastClick = {
            "id": again ? "" : windowId,
            "at": now
        };
        _pick(windowId);
        if (again)
            openSelected();
    }
    function _pick(windowId) {
        _keyCursor = false;
        _clickInMap = true;
        selectedId = windowId;
        _clickInMap = false;
        forceActiveFocus(Qt.MouseFocusReason);
    }
    function _clickZone(cellId) {
        _lastClick = {
            "id": "",
            "at": 0
        };
        if (canPlace)
            map.placeNavigationWindowInZone(selectedId, cellId);
        else if (!selectedWindow)
            map.activate(cellId);
    }
    // `position` is a position of the stage. With no position, the menu is on the selected window.
    function _openMenu(windowId, position) {
        if (!open || draggingWindow)
            return;
        menu.byKey = position === undefined;
        if (!menu.byKey)
            _pick(windowId);
        const window = selectedWindow;
        if (!window)
            return;
        const card = windowList.itemAtIndex(cardWindows.findIndex(w => w.windowId === selectedId));
        const place = stageScreen.windowItem(selectedId) ?? card ?? stageScreen;
        const at = position ?? place.mapToItem(root, place.width / 2, place.height / 2);
        const names = [];
        for (let i = 0; i < workspaceCards.count; ++i)
            names.push(workspaceCards.itemAt(i)?.label ?? "");
        menu.madeFor = _menuPlaces();
        menu.openFor(window, places.titleOf(window), Qt.point(at.x, at.y), names, currentDesktop, canPlace ? map.cells : []);
    }
    // The workspaces and the zones can change while the menu is open, and its entries are then wrong.
    function _menuPlaces(): string {
        const ids = [];
        for (let i = 0; i < workspaceCards.count; ++i)
            ids.push(workspaceCards.itemAt(i)?.model.workspaceId ?? "");
        return JSON.stringify([currentDesktop, ids, canPlace ? places.cells.map(cell => cell.id) : []]);
    }
    function _checkMenu() {
        if (menu.shown && menu.madeFor !== _menuPlaces())
            menu.close();
    }
    function desktopAtPoint(stageX, stageY) {
        if (!side.visible)
            return -1;
        return side.indexAt(root.mapToItem(side, stageX, stageY));
    }
    function startWindowDrag(source, windowId, stageX, stageY, shift, front) {
        if (!open || !windowId || !windows.some(w => w.windowId === windowId))
            return;
        mapReveal.stop();
        menu.shown = false;
        dragX = stageX;
        dragY = stageY;
        _dragShift = shift;
        _dragSource = source;
        _dragFront = front ?? "";
        dragWindowId = windowId;
        // Escape and Shift are keys of the drag.
        forceActiveFocus(Qt.MouseFocusReason);
    }
    function updateWindowDrag(source, stageX, stageY, shift) {
        if (!draggingWindow || source !== _dragSource)
            return;
        dragX = stageX;
        dragY = stageY;
        _dragShift = shift;
    }
    // A window can lose its place while the places change. The drag, which is a part of them, ends after that.
    Timer {
        id: lostDrag
        interval: 0
        onTriggered: root.cancelWindowDrag()
    }
    function cancelWindowDrag() {
        lostDrag.stop();
        const source = _dragSource;
        _dragSource = null;
        dragWindowId = "";
        _dragFront = "";
        _dragShift = false;
        if (source && typeof source.cancelDrag === "function")
            source.cancelDrag();
    }
    function finishWindowDrag(source) {
        if (!draggingWindow || source !== _dragSource)
            return;
        const id = dragWindowId, desktop = dropDesktopIndex, target = dropTarget;
        cancelWindowDrag();
        if (desktop >= 0)
            moveToDesktop(id, desktop);
        else
            places.drop(id, target);
    }
    function moveToDesktop(windowId, index) {
        if (map && index >= 0 && index < desktopCount && index !== currentDesktop)
            map.moveNavigationWindowToDesktop(windowId, index);
    }
    Keys.onPressed: event => {
        // The other keys wait until the drag ends.
        if (draggingWindow && [Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down, Qt.Key_Home, Qt.Key_End, Qt.Key_Return, Qt.Key_Enter, Qt.Key_Tab, Qt.Key_Backtab].includes(event.key)) {
            event.accepted = true;
            return;
        }
        switch (event.key) {
        case Qt.Key_Menu:
            _openMenu();
            break;
        case Qt.Key_F10:
            if (!(event.modifiers & Qt.ShiftModifier))
                return;
            _openMenu();
            break;
        case Qt.Key_Shift:
            if (!draggingWindow)
                return;
            _dragShift = true;
            break;
        case Qt.Key_Escape:
            if (draggingWindow)
                cancelWindowDrag();
            else
                closeRequested();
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
            openSelected();
            break;
        default:
            return;
        }
        event.accepted = true;
    }
    Keys.onReleased: event => {
        if (event.key === Qt.Key_Shift && draggingWindow) {
            _dragShift = false;
            event.accepted = true;
        }
    }

    WindowPlaces {
        id: places

        map: root.map
        appsModel: root.appsModel
        // The window of a drag stays in front until the drag ends.
        fronts: [root._dragFront, root.selectedId]
        movesColumns: true
        onCellsChanged: Qt.callLater(root._checkMenu)
    }

    // The last pointer on the stage was a finger, until the mouse moves.
    property bool _touched: false

    // The matching input region lets clicks reach the bar's own layer surface.
    StageBackdrop {
        anchors.fill: parent
        bar: root.barRect
    }
    MouseArea {
        objectName: "stage-ground"
        anchors.fill: parent
        onClicked: root.closeRequested()
    }

    // The workspaces. A list that is longer than the screen scrolls.
    Item {
        id: side

        readonly property real maxHeight: root.area.height - 2 * Design.Metrics.pageMargin
        readonly property real room: Design.Metrics.focusOffset

        function indexAt(position: point): int {
            if (!workspaceList.contains(side.mapToItem(workspaceList, position)))
                return -1;
            // Not with mapToItem(), which does not tell a binding that the list scrolls.
            const at = Qt.point(position.x, position.y + workspaceList.contentY);
            for (let i = 0; i < workspaceCards.count; ++i) {
                const card = workspaceCards.itemAt(i);
                if (card && at.x >= card.x && at.x <= card.x + card.width && at.y >= card.y && at.y <= card.y + card.height)
                    return i;
            }
            return -1;
        }
        function show(index: int) {
            const card = workspaceCards.itemAt(index);
            if (card)
                workspaceList.contentY = Math.max(0, Math.min(card.y, Math.max(workspaceList.contentY, card.y + card.height + 2 * room - workspaceList.height)));
        }

        x: Design.Metrics.pageMargin
        y: root.area.y + (root.area.height - height) / 2
        width: root.sideWidth
        height: workspaceList.height - 2 * room + (addWorkspace.visible ? addWorkspace.height + Design.Metrics.gap : 0)
        visible: root.desktopCount > 0 || addWorkspace.visible

        Flickable {
            id: workspaceList

            objectName: "stage-workspaces"
            // The list reaches out by the room of a focus ring on each side.
            x: -side.room
            y: -side.room
            width: side.width + 2 * side.room
            height: Math.min(contentHeight, side.maxHeight - (addWorkspace.visible ? addWorkspace.height + Design.Metrics.gap : 0) + 2 * side.room)
            contentWidth: width
            contentHeight: workspaceColumn.height + 2 * side.room
            interactive: contentHeight > height + 1
            clip: interactive
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            Column {
                id: workspaceColumn

                x: side.room
                y: side.room
                spacing: Design.Metrics.gap

                Repeater {
                    id: workspaceCards

                    model: root.workspaces ? root.workspaces.model : null
                    onItemAdded: Qt.callLater(root._checkMenu)
                    onItemRemoved: Qt.callLater(root._checkMenu)

                    StageWorkspace {
                        id: workspace

                        required property int index
                        required property var model
                        // The factory returns the shared live map for the current desktop.
                        // Re-resolve every card when that desktop changes.
                        readonly property var map: root.currentDesktop >= 0 && root.mapFor ? root.mapFor(index) : null

                        objectName: "stage-workspace-" + index
                        width: root.sideWidth
                        // The list gives a workspace with no name of its own a name with its number. Only the name
                        // from the user shows.
                        name: root.workspaces.entries ? root.workspaces.entries[index]?.name ?? "" : model.name
                        label: model.name
                        current: model.isActive
                        canRemove: model.canRemove
                        dropTarget: root.dropDesktopIndex === index
                        dragging: root.draggingWindow
                        touched: root._touched
                        windows: places.pictureOf(map, [], [], current ? root.selectedId : "")
                        windowCount: places.windowsOf(map, [], []).length
                        screenName: current ? root.activeScreenName : ""
                        livePreview: root.open && root.visible
                        onClicked: root.workspaces.switchTo(model.workspaceId)
                        onRemoveRequested: root.workspaces.removeWorkspace(model.workspaceId)

                        Connections {
                            target: workspace.button

                            function onActiveFocusChanged() {
                                if (workspace.button.activeFocus)
                                    side.show(workspace.index);
                            }
                        }
                    }
                }
            }
        }

        // Only a compositor with fixed workspaces has this button.
        AbstractButton {
            id: addWorkspace

            objectName: "stage-add-workspace"
            anchors.bottom: parent.bottom
            width: parent.width
            height: Design.Metrics.fieldHeight
            visible: root.workspaces?.canCreateWorkspace === true
            enabled: visible && !root.draggingWindow
            opacity: Design.Theme.disabledOpacity(addWorkspace)
            hoverEnabled: true
            scale: down ? Design.Metrics.pressScale : 1
            onClicked: root.workspaces.createWorkspace()

            Accessible.role: Accessible.Button
            Accessible.name: qsTr("New workspace")

            Behavior on scale {
                Design.SnapSpring {
                    epsilon: 0.002
                }
            }

            Keys.onReturnPressed: event => {
                if (!event.isAutoRepeat)
                    click();
            }
            Keys.onEnterPressed: event => {
                if (!event.isAutoRepeat)
                    click();
            }

            background: Rectangle {
                radius: Design.Metrics.radiusCard
                color: addWorkspace.enabled && addWorkspace.hovered ? Design.Theme.hover : Design.Theme.card

                Behavior on color {
                    Design.Tint {}
                }

                Design.FocusRing {
                    target: addWorkspace
                    around: parent.radius
                }
            }
            contentItem: Item {
                Row {
                    anchors.centerIn: parent
                    spacing: Design.Metrics.space6

                    Design.Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "plus"
                        size: Design.Metrics.iconSmall
                        color: Design.Theme.muted
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, addWorkspace.width - Design.Metrics.iconSmall - 3 * Design.Metrics.space6)
                        elide: Text.ElideRight
                        text: qsTr("New workspace")
                        textFormat: Text.PlainText
                        color: Design.Theme.muted
                        font.family: Design.Metrics.fontUi
                        font.pixelSize: Design.Metrics.textCaption
                        font.weight: Design.Metrics.weightBody
                    }
                }
            }
        }
    }

    StageScreen {
        id: stageScreen

        objectName: "stage-screen"
        x: root.previewRect.x
        y: root.previewRect.y
        width: root.previewRect.width
        height: root.previewRect.height
        layout: places
        selectedId: root.selectedId
        cursorShown: root._cursorShown
        canPlace: root.canPlace
        waitsForClick: mapReveal.running
        draggable: !menu.holdsPress
        livePreviews: root.open && root.visible
        animated: root.open && root._settled && !Motion.reducedMotion
        draggedId: root.dragWindowId
        target: root.dropDesktopIndex >= 0 ? {
            "kind": "",
            "id": ""
        } : root.dropTarget
        onWindowClicked: windowId => root._clickWindow(windowId)
        onTabPicked: windowId => root._pick(windowId)
        onZoneClicked: cellId => root._clickZone(cellId)
        onMenuRequested: (windowId, position) => root._openMenu(windowId, root.mapFromItem(null, position))
        onDragStarted: (handler, windowId, front, position, shift) => {
            const p = root.mapFromItem(null, position);
            root.startWindowDrag(handler, windowId, p.x, p.y, shift, front);
        }
        onDragMoved: (handler, position, shift) => {
            const p = root.mapFromItem(null, position);
            root.updateWindowDrag(handler, p.x, p.y, shift);
        }
        onDragFinished: handler => root.finishWindowDrag(handler)
        onDragCanceled: handler => {
            if (handler === root._dragSource)
                lostDrag.restart();
        }
    }

    ListView {
        id: windowList
        objectName: "stage-window-list"
        readonly property real cardHeight: 48
        readonly property real cardWidth: Math.max(150, Math.min(220, root.previewRect.width))
        readonly property real cardsWidth: count * (cardWidth + Design.Metrics.gap) - Design.Metrics.gap
        // The list reaches one ring room past the cards on each side. The cards are 8 px below the screen,
        // in its middle.
        width: Math.min(cardsWidth, root.previewRect.width) + 2 * Design.Metrics.focusOffset
        height: cardHeight + 2 * Design.Metrics.focusOffset
        x: Math.round(root.previewRect.x + (root.previewRect.width - width) / 2)
        y: root.previewRect.y + root.previewRect.height + Design.Metrics.gap - Design.Metrics.focusOffset
        visible: count > 0
        onWidthChanged: Qt.callLater(root.revealSelection)
        orientation: ListView.Horizontal
        // 8 px between the cards: each cell holds the room of a ring.
        spacing: 8 - 2 * Design.Metrics.focusOffset
        clip: true
        keyNavigationEnabled: false
        // ScrollBar and WheelHandler scroll this strip so horizontal card drags
        // toward the workspaces are not stolen by Flickable panning.
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        model: ListModel {
            id: cardKeys
        }
        // Outside the list, which would put the bar at the edge of the clip.
        // The bar keeps its place below the cards: one ring room inside the
        // list at the sides, and one ring room past its end.
        ScrollBar.horizontal: ScrollBar {
            objectName: "stage-window-list-scroll-bar"
            parent: windowList.parent
            anchors.left: windowList.left
            anchors.right: windowList.right
            anchors.bottom: windowList.bottom
            anchors.leftMargin: Design.Metrics.focusOffset
            anchors.rightMargin: Design.Metrics.focusOffset
            anchors.bottomMargin: -Design.Metrics.focusOffset
            visible: windowList.visible && policy !== ScrollBar.AlwaysOff
        }
        // A horizontal strip should respond to the usual vertical wheel too;
        // otherwise a mouse wheel appears to do nothing unless the user finds
        // the tiny scrollbar handle.
        WheelHandler {
            target: null
            onWheel: event => {
                const delta = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x;
                if (delta === 0)
                    return;
                const maximum = Math.max(0, windowList.contentWidth - windowList.width);
                windowList.contentX = Math.max(0, Math.min(maximum, windowList.contentX - delta));
                event.accepted = true;
            }
        }
        delegate: WindowMapCard {
            id: windowCard
            required property string key
            required property int index
            readonly property var window: root.cardWindows.find(entry => entry.windowId === key) ?? ({})
            ringRoom: Design.Metrics.focusOffset
            width: windowList.cardWidth + 2 * ringRoom
            height: windowList.height
            focusPolicy: Qt.NoFocus
            row: true
            windowInfo: window
            Accessible.name: places.titleOf(window)
            Accessible.description: places.stateOf(window)
            Accessible.selected: root.selectedId === key
            iconName: places.iconOf(window)
            colorIndex: window.colorIndex >= 0 ? window.colorIndex : index
            // The selection is the cursor of the keyboard after an arrow
            // key, and a selection with no ring otherwise.
            cursor: root._cursorShown && root.selectedId === key
            selected: !root._cursorShown && root.selectedId === key
            draggable: !menu.holdsPress
            onPressed: cardHold.reset()
            onCanceled: cardHold.reset()
            onClicked: {
                if (cardHold.takesClick())
                    return;
                root._keyCursor = false;
                root.selectedId = windowId;
                root.forceActiveFocus();
            }
            onDoubleClicked: root.openSelected()
            TapHandler {
                acceptedButtons: Qt.RightButton
                acceptedDevices: PointerDevice.AllDevices & ~PointerDevice.TouchScreen
                onTapped: point => root._openMenu(windowCard.windowId, root.mapFromItem(null, point.scenePosition))
            }
            LongTouch {
                id: cardHold
                onHeld: position => root._openMenu(windowCard.windowId, root.mapFromItem(null, position))
            }
            onDragStarted: (localX, localY) => {
                const p = windowCard.mapToItem(root, localX, localY);
                root.startWindowDrag(windowCard, windowId, p.x, p.y, dragShift, "");
            }
            onDragMoved: (localX, localY) => {
                const p = windowCard.mapToItem(root, localX, localY);
                root.updateWindowDrag(windowCard, p.x, p.y, dragShift);
            }
            onDragFinished: root.finishWindowDrag(windowCard)
            onDragCanceled: if (root._dragSource === windowCard)
                root.cancelWindowDrag()
        }
    }

    Item {
        id: footer

        objectName: "stage-footer"
        x: root.previewRect.x
        y: (windowList.visible ? windowList.y + windowList.height - Design.Metrics.focusOffset : root.previewRect.y + root.previewRect.height) + Design.Metrics.gapSection
        width: root.previewRect.width
        height: controls.height

        Column {
            id: controls

            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Design.Metrics.gapLoose

            // The part of the strip in view.
            Rectangle {
                objectName: "stage-strip-bar"
                anchors.horizontalCenter: parent.horizontalCenter
                width: 200
                height: 4
                radius: 2
                color: Design.Theme.track
                opacity: stageScreen.overflows ? 1 : 0

                Behavior on opacity {
                    Design.Fade {}
                }

                Rectangle {
                    objectName: "stage-strip-view"
                    x: parent.width * stageScreen.viewStart
                    width: parent.width * stageScreen.viewSize
                    height: parent.height
                    radius: 2
                    color: Design.Theme.accent
                }

                // A window that wants attention and whose dot is not in view has it here, at its place in the strip.
                // The dot is higher than the bar, and a space around it cuts the bar, so it does not need its color.
                Repeater {
                    model: stageScreen.attention

                    Rectangle {
                        id: mark

                        required property var modelData
                        readonly property bool before: modelData.from < stageScreen.viewStart
                        readonly property real at: before ? modelData.from : modelData.to

                        objectName: "stage-strip-urgent"
                        anchors.verticalCenter: parent.verticalCenter
                        x: Math.max(0, Math.min(parent.width - dot.width, parent.width * at - dot.width / 2)) - Design.Metrics.space2
                        width: dot.width + 2 * Design.Metrics.space2
                        height: width
                        radius: width / 2
                        color: Design.Theme.desktop
                        visible: before || modelData.to > stageScreen.viewStart + stageScreen.viewSize

                        Accessible.role: Accessible.Indicator
                        Accessible.name: qsTr("%1 needs attention").arg(modelData.title)

                        Design.Badge {
                            id: dot

                            anchors.centerIn: parent
                        }
                    }
                }
            }

            // The next choice or a change of the desktop removes it.
            Design.InlineMessage {
                objectName: "stage-refusal"
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.max(placement.width, 320)
                visible: text !== ""
                kind: "error"
                text: placement.refusal
                onTextChanged: if (text && root._settled)
                    Accessible.announce(text, Accessible.Polite)
            }

            // A press on the choice does not go to the ground. The choice lets a finger through.
            MouseArea {
                anchors.horizontalCenter: parent.horizontalCenter
                width: placement.width
                height: placement.height

                PlacementChoice {
                    id: placement

                    objectName: "stage-placement"
                    map: root.map
                }
            }
        }
    }

    component Finger: PointHandler {
        acceptedDevices: PointerDevice.TouchScreen
        onPointChanged: if (active)
            mouse.last = point.scenePosition
        // At the end of the touch, because a button that shows takes the press as its own.
        onActiveChanged: if (!active)
            root._touched = true
    }

    HoverHandler {
        id: mouse

        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        // A pointer that stands still also gives points, and Qt gives the place of a finger as a hover of the mouse.
        property point last
        onPointChanged: {
            if (!hovered || firstFinger.active || secondFinger.active || point.scenePosition === last)
                return;
            last = point.scenePosition;
            root._touched = false;
        }
    }

    // Above the buttons, because a button takes the press from an item below it. A hover handler here would
    // take the hover from the buttons.
    Item {
        anchors.fill: parent

        // A handler follows one finger. The second handler takes the finger that comes while the first one is down.
        Finger {
            id: firstFinger
        }
        Finger {
            id: secondFinger
        }
    }

    StageMenu {
        id: menu

        // The Menu key opened it, so the cursor of the keyboard comes back.
        property bool byKey: false
        // The menu has the press. A press beside the menu closes it, and that press must not start a drag.
        property bool holdsPress: false

        function _release() {
            holdsPress = shown;
        }

        onShownChanged: {
            if (shown)
                holdsPress = true;
            else
                Qt.callLater(_release);
        }

        objectName: "stage-menu"
        anchors.fill: parent
        boundsMargin: Design.Metrics.space8
        onOpenRequested: root.openSelected()
        onMoveRequested: (windowId, index) => {
            if (madeFor === root._menuPlaces())
                root.moveToDesktop(windowId, index);
        }
        onPlaceRequested: (windowId, zoneId) => {
            if (madeFor === root._menuPlaces())
                root.map.placeNavigationWindowInZone(windowId, zoneId);
        }
        onClosed: if (root.open)
            root.forceActiveFocus(byKey ? Qt.TabFocusReason : Qt.OtherFocusReason)
    }

    // The window of the drag, below the pointer.
    Item {
        id: ghost

        objectName: "stage-drag-ghost"
        readonly property bool addsTab: stageScreen.target.kind === "tab"

        visible: root.draggingWindow
        width: addsTab ? tabPill.width : dragCard.width
        height: addsTab ? tabPill.height : dragCard.height
        x: Math.max(0, Math.min(root.width - width, root.dragX - width / 2))
        y: Math.max(0, Math.min(root.height - height, root.dragY + Design.Metrics.space12))

        WindowDragCard {
            id: dragCard

            visible: !ghost.addsTab
            text: root.dragWindow ? places.titleOf(root.dragWindow) : ""
            iconSource: places.iconOf(root.dragWindow)
        }

        Rectangle {
            id: tabPill

            objectName: "stage-tab-pill"
            visible: ghost.addsTab
            width: tabRow.implicitWidth + 2 * Design.Metrics.space12
            height: Design.Metrics.controlHeight
            radius: Design.Metrics.radiusControl
            color: Design.Theme.surface
            border.width: Design.Metrics.focusWidth
            border.color: Design.Theme.accent

            Row {
                id: tabRow

                anchors.centerIn: parent
                spacing: Design.Metrics.space6

                Design.Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "tabs"
                    size: Design.Metrics.iconSmall
                    color: Design.Theme.accent
                }

                Text {
                    objectName: "stage-tab-text"
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, 320)
                    text: qsTr("Add %1 as tab").arg(dragCard.text)
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Design.Theme.text
                    font.family: Design.Metrics.fontUi
                    font.pixelSize: Design.Metrics.textLabel
                    font.weight: Design.Metrics.weightStrong
                }
            }
        }
    }
}
