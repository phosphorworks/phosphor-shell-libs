// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Phosphor.Theme
import Phosphor.Design as Design

// A Control, not a FocusScope: the focus reason tells Tab from a click.
Control {
    id: root
    property var map: null
    property bool selectOnly: false
    property bool livePreviews: true
    property string selectedId: ""
    readonly property var windows: map ? (map.windows ?? map.cells.filter(c => c.occupied && c.windowId)) : []
    readonly property int selectedIndex: windows.findIndex(w => w.windowId === selectedId)
    readonly property var selectedWindow: selectedIndex >= 0 ? windows[selectedIndex] : null
    readonly property bool scrolling: map && map.mode === 2
    readonly property bool verticalScrolling: scrolling && !!(map.lens && map.lens.vertical)
    readonly property int firstVisibleWindowIndex: {
        const index = windows.findIndex(w => !w.offscreen && !w.minimized);
        return Math.max(0, index);
    }
    readonly property int visibleWindowCount: Math.max(1, windows.filter(w => !w.offscreen && !w.minimized).length)
    readonly property bool wide: width >= 540
    property Item _dragCard: null
    property string _tabDragFromId: ""
    property int _tabDragFromColumn: -1
    property string _tabDropTargetId: ""
    signal activated(string windowId)
    implicitWidth: 654
    implicitHeight: (wide ? 222 : 456) + (scrolling ? 44 : 0)
    // One Tab stop: Tab and Backtab reach the navigator. A click gives it
    // no focus and shows no ring.
    focusPolicy: Qt.TabFocus
    // The Tab stop is a list of windows for a screen reader. The description
    // tells the title of the selected window.
    Accessible.role: Accessible.List
    Accessible.name: qsTr("Windows")
    Accessible.description: selectedWindow ? (selectedWindow.title || "") : ""

    // True when the keyboard put the cursor on the selection: Tab or Backtab
    // into the navigator, or an arrow key, Home or End. Then it has the focus
    // ring. A click, the first selection, a new opening and the loss of focus
    // make it a selection in the text role. The navigator is one Tab stop:
    // its cards take no focus, and the ring shows only while the navigator
    // itself has the focus.
    property bool _keyCursor: false
    readonly property bool _cursorShown: _keyCursor && Window.activeFocusItem === root
    onVisualFocusChanged: {
        if (visualFocus)
            _keyCursor = true;
    }
    function _moveByKey(index) {
        _keyCursor = true;
        select(index);
    }
    function select(index) {
        if (!windows.length) {
            selectedId = "";
            return;
        }
        const i = Math.max(0, Math.min(windows.length - 1, index));
        selectedId = windows[i].windowId;
        titles.positionViewAtIndex(i, ListView.Contain);
        strip.positionViewAtIndex(i, ListView.Contain);
    }
    function openSelection() {
        if (!selectedWindow || !map)
            return;
        if (typeof map.activateNavigationWindow === "function")
            map.activateNavigationWindow(selectedId);
        else
            map.activate(selectedWindow.id);
        activated(selectedId);
    }
    function choose(index) {
        _keyCursor = false;
        select(index);
        if (!selectOnly)
            openSelection();
    }
    function _columnIndexOf(entry) {
        if (!entry || entry.columnIndex === undefined || entry.columnIndex === null)
            return -1;
        const idx = Number(entry.columnIndex);
        return isNaN(idx) ? -1 : idx;
    }
    function _stripWindowAt(localX, localY, exceptWindowId, exceptColumn) {
        if (!root.scrolling || localX < 0 || localX > strip.width || localY < 0 || localY > strip.height)
            return "";
        const idx = strip.indexAt(localX + strip.contentX, localY + strip.contentY);
        if (idx < 0 || idx >= root.windows.length)
            return "";
        const target = root.windows[idx];
        const winId = target && target.windowId ? String(target.windowId) : "";
        if (winId === "" || winId === exceptWindowId)
            return "";
        if (target.columnIndex !== undefined && target.columnIndex !== null) {
            const targetCol = Number(target.columnIndex);
            if (isNaN(targetCol) || targetCol < 0)
                return "";
            if (exceptColumn >= 0 && targetCol === exceptColumn)
                return "";
        }
        return winId;
    }
    function cancelTabDrag() {
        const card = _dragCard;
        _dragCard = null;
        _tabDragFromId = "";
        _tabDragFromColumn = -1;
        _tabDropTargetId = "";
        if (card && typeof card.cancelDrag === "function")
            card.cancelDrag();
    }
    function reconcile() {
        if (selectedIndex < 0) {
            // The window of the cursor went. While the navigator has the
            // focus, the cursor goes to the next selection with its ring.
            if (!activeFocus)
                _keyCursor = false;
            select(Math.max(0, windows.findIndex(w => w.focused)));
        } else
            select(selectedIndex);
    }
    // A timer of the navigator, not Qt.callLater(): the timer goes with the
    // navigator, so no call comes after the navigator is gone.
    Timer {
        id: reconcileLater
        interval: 0
        onTriggered: root.reconcile()
    }
    onWindowsChanged: reconcileLater.restart()
    onActiveFocusChanged: {
        if (!activeFocus)
            _keyCursor = false;
    }
    onVisibleChanged: {
        _keyCursor = false;
        if (!visible)
            cancelTabDrag();
    }
    onMapChanged: cancelTabDrag()
    onScrollingChanged: {
        if (!scrolling)
            cancelTabDrag();
    }
    Component.onCompleted: reconcile()
    Keys.onPressed: event => {
        switch (event.key) {
        case Qt.Key_Escape:
            if (_tabDragFromId !== "") {
                cancelTabDrag();
                break;
            }
            return;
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
        if (event.key === Qt.Key_Shift && _tabDragFromId !== "") {
            cancelTabDrag();
            event.accepted = true;
        }
    }

    GridLayout {
        anchors.fill: parent
        columns: root.wide ? 2 : 1
        columnSpacing: 20
        rowSpacing: 12
        Rectangle {
            id: mapCanvas
            Layout.fillWidth: true
            Layout.preferredWidth: root.wide ? (root.width - 20) * 1.7 / 2.7 : root.width
            Layout.preferredHeight: 222
            Layout.minimumWidth: 0
            color: Appearance.recess
            radius: Appearance.radius * 0.6
            clip: true
            Repeater {
                model: !root.scrolling && root.map ? root.map.cells : []
                WindowMapCard {
                    id: card
                    required property var modelData
                    required property int index
                    focusPolicy: Qt.NoFocus
                    colorIndex: modelData.colorIndex >= 0 ? modelData.colorIndex : index
                    windowInfo: modelData
                    iconName: modelData.iconName || ""
                    livePreview: root.livePreviews && root.visible
                    x: 5 + modelData.x * (mapCanvas.width - 10)
                    y: 5 + modelData.y * (mapCanvas.height - 10)
                    width: Math.max(1, modelData.w * (mapCanvas.width - 10) - 4)
                    height: Math.max(1, modelData.h * (mapCanvas.height - 10) - 4)
                    // The selection is the cursor of the keyboard after an
                    // arrow key, and a selection in the text role otherwise.
                    cursor: root._cursorShown && !!modelData.windowId && root.selectedId === modelData.windowId
                    selected: !root._cursorShown && !!modelData.windowId && root.selectedId === modelData.windowId
                    draggable: !!modelData.windowId
                    onClicked: {
                        const index = root.windows.findIndex(w => w.windowId === modelData.windowId);
                        if (index >= 0)
                            root.choose(index);
                        else if (root.map && root.selectedWindow)
                            root.map.placeNavigationWindowInZone(root.selectedId, modelData.id);
                        else if (root.map)
                            root.map.activate(modelData.id);
                    }
                    onDragFinished: (localX, localY) => {
                        const point = card.mapToItem(mapCanvas, localX, localY);
                        const x = (point.x - 5) / (mapCanvas.width - 10), y = (point.y - 5) / (mapCanvas.height - 10);
                        const target = root.map.cells.find(c => x >= c.x && x < c.x + c.w && y >= c.y && y < c.y + c.h);
                        if (target && target.id !== modelData.id)
                            root.map.moveCell(modelData.id, target.id);
                    }
                }
            }
            ListView {
                id: strip
                objectName: "windowStrip"
                anchors.fill: parent
                anchors.margins: 5
                // The strip reaches out by the room of a ring on its leading
                // sides, so each card keeps its place and its size.
                anchors.leftMargin: 5 - Design.Metrics.focusOffset
                anchors.topMargin: 5 - Design.Metrics.focusOffset
                visible: root.scrolling
                keyNavigationEnabled: false
                orientation: root.verticalScrolling ? ListView.Vertical : ListView.Horizontal
                // 8 px between the cards: each cell holds the room of a ring.
                spacing: 8 - 2 * Design.Metrics.focusOffset
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.scrolling ? root.windows : []
                ScrollBar.horizontal: ScrollBar {
                    policy: root.verticalScrolling ? ScrollBar.AlwaysOff : ScrollBar.AlwaysOn
                    height: 5
                }
                ScrollBar.vertical: ScrollBar {
                    policy: root.verticalScrolling ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    width: 5
                }
                delegate: WindowMapCard {
                    id: stripCard
                    required property var modelData
                    required property int index
                    readonly property bool inViewport: root.verticalScrolling ? (stripCard.y + stripCard.height > strip.contentY && stripCard.y < strip.contentY + strip.height) : (stripCard.x + stripCard.width > strip.contentX && stripCard.x < strip.contentX + strip.width)
                    ringRoom: Design.Metrics.focusOffset
                    // The card is 104 px wide, and 196 px tall in a row. The
                    // cell adds the room of the ring. A vertical card ends 10 px before
                    // the end of the strip, clear of its scroll bar.
                    width: root.verticalScrolling ? Math.max(104, strip.width - 10 - ringRoom) + 2 * ringRoom : 104 + 2 * ringRoom
                    focusPolicy: Qt.NoFocus
                    height: root.verticalScrolling ? 104 + 2 * ringRoom : 196 + 2 * ringRoom
                    colorIndex: modelData.colorIndex >= 0 ? modelData.colorIndex : index
                    windowInfo: modelData
                    iconName: modelData.iconName || ""
                    row: root.verticalScrolling
                    livePreview: root.livePreviews && root.visible && !row && inViewport
                    cursor: root._cursorShown && root.selectedId === modelData.windowId
                    selected: !root._cursorShown && root.selectedId === modelData.windowId
                    draggable: !!modelData.windowId
                    dragAcceptedModifiers: Qt.ShiftModifier
                    tabDropTarget: root._tabDropTargetId !== "" && root._tabDropTargetId === modelData.windowId
                    onClicked: root.choose(index)
                    onDragStarted: (localX, localY) => {
                        root._dragCard = stripCard;
                        root._tabDragFromId = modelData.windowId ? String(modelData.windowId) : "";
                        root._tabDragFromColumn = root._columnIndexOf(modelData);
                        const p = stripCard.mapToItem(strip, localX, localY);
                        root._tabDropTargetId = root._stripWindowAt(p.x, p.y, root._tabDragFromId, root._tabDragFromColumn);
                    }
                    onDragMoved: (localX, localY) => {
                        if (root._dragCard !== stripCard)
                            return;
                        const p = stripCard.mapToItem(strip, localX, localY);
                        root._tabDropTargetId = root._stripWindowAt(p.x, p.y, root._tabDragFromId, root._tabDragFromColumn);
                    }
                    onDragFinished: (localX, localY) => {
                        if (root._dragCard !== stripCard)
                            return;
                        const fromId = root._tabDragFromId;
                        const fromCol = root._tabDragFromColumn;
                        const p = stripCard.mapToItem(strip, localX, localY);
                        const toId = root._stripWindowAt(p.x, p.y, fromId, fromCol);
                        root._dragCard = null;
                        root._tabDragFromId = "";
                        root._tabDragFromColumn = -1;
                        root._tabDropTargetId = "";
                        if (fromId !== "" && toId !== "" && fromId !== toId && root.map && typeof root.map.tabCell === "function")
                            root.map.tabCell(fromId, toId);
                    }
                    onDragCanceled: {
                        if (root._dragCard === stripCard) {
                            root._dragCard = null;
                            root._tabDragFromId = "";
                            root._tabDragFromColumn = -1;
                            root._tabDropTargetId = "";
                        }
                    }
                }
                Rectangle {
                    parent: strip.contentItem
                    // 2 px around the cards in view. Each card sits after the
                    // room of its ring.
                    readonly property real room: Design.Metrics.focusOffset
                    x: (root.verticalScrolling ? 0 : root.firstVisibleWindowIndex * 112) + room - 2
                    y: (root.verticalScrolling ? root.firstVisibleWindowIndex * 112 : 0) + room - 2
                    width: root.verticalScrolling ? Math.max(1, strip.width - 6 - room) : root.visibleWindowCount * 112 - 4
                    height: root.verticalScrolling ? root.visibleWindowCount * 112 - 4 : 200
                    visible: root.windows.length > 0
                    radius: 8
                    color: "transparent"
                    border.width: 2
                    border.color: Qt.alpha(Appearance.text, 0.65)
                }
            }
        }
        ListView {
            id: titles
            objectName: "windowTitles"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: root.wide ? (root.width - 20) / 2.7 : root.width
            Layout.preferredHeight: 222
            // The list reaches out by the room of a ring on each side, so a
            // row keeps the width of the column and its ring shows whole.
            Layout.leftMargin: -Design.Metrics.focusOffset
            Layout.rightMargin: -Design.Metrics.focusOffset
            clip: true
            keyNavigationEnabled: false
            // 6 px between the rows: each cell holds the room of a ring.
            spacing: 6 - 2 * Design.Metrics.focusOffset
            boundsBehavior: Flickable.StopAtBounds
            model: root.windows
            ScrollBar.vertical: ScrollBar {
                active: titles.contentHeight > titles.height
            }
            delegate: WindowMapCard {
                required property var modelData
                required property int index
                ringRoom: Design.Metrics.focusOffset
                width: titles.width
                height: 56 + 2 * ringRoom
                focusPolicy: Qt.NoFocus
                row: true
                colorIndex: modelData.colorIndex >= 0 ? modelData.colorIndex : index
                windowInfo: modelData
                iconName: modelData.iconName || ""
                livePreview: false
                cursor: root._cursorShown && root.selectedId === modelData.windowId
                selected: !root._cursorShown && root.selectedId === modelData.windowId
                onClicked: root.choose(index)
            }
            Text {
                anchors.centerIn: parent
                width: parent.width
                visible: !root.windows.length
                text: qsTr("No windows in this workspace")
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
                color: Appearance.muted
                font.family: Tokens.font_family_ui
                font.pixelSize: 11
                font.weight: Design.Metrics.weightBody
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.columnSpan: root.wide ? 2 : 1
            Layout.preferredHeight: 32
            visible: root.scrolling
            Design.PushButton {
                text: qsTr("← Previous")
                font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                enabled: root.selectedIndex > 0
                onClicked: {
                    root._keyCursor = false;
                    root.select(root.selectedIndex - 1);
                }
            }
            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Window %1 of %2 · Drag scrollbar to browse").arg(Math.max(0, root.selectedIndex + 1)).arg(root.windows.length)
                color: Appearance.muted
                font.family: Tokens.font_family_ui
                font.pixelSize: 10
                font.weight: Design.Metrics.weightBody
                elide: Text.ElideRight
            }
            Design.PushButton {
                text: qsTr("Next →")
                font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                enabled: root.selectedIndex >= 0 && root.selectedIndex < root.windows.length - 1
                onClicked: {
                    root._keyCursor = false;
                    root.select(root.selectedIndex + 1);
                }
            }
        }
    }
}
