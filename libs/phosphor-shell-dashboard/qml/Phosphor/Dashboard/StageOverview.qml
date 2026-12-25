// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Style as Style
import Phosphor.Theme
import Phosphor.Widgets

// A Control, not a FocusScope: the focus reason tells Tab from a click.
Control {
    id: root
    property var workspaces: null
    property var mapFor: null
    property var surfaceEffects: null
    property string screenName: ""
    property bool open: false
    readonly property string activeScreenName: root.screenName !== "" ? root.screenName : (root.map && root.map.screenName ? String(root.map.screenName) : "")
    readonly property bool fullScreen: true
    readonly property int desktopCount: workspaces ? workspaces.count : 0
    readonly property int currentDesktop: workspaces ? workspaces.activeIndex - 1 : 0
    // A compositor can give no list of its workspaces, and a list can have no current one. The overview
    // then tells no number.
    readonly property bool hasCurrentDesktop: desktopCount > 0 && currentDesktop >= 0
    readonly property var map: mapFor ? mapFor(currentDesktop) : null
    readonly property var windows: map ? (map.windows ?? []) : []
    property string selectedId: ""
    readonly property int selectedIndex: windows.findIndex(w => w.windowId === selectedId)
    readonly property var selectedWindow: selectedIndex >= 0 ? windows[selectedIndex] : null
    property string dragCellId: ""
    property string dragWindowId: ""
    property string dragLabel: ""
    property color dragHue: Appearance.accent
    property real dragX: 0
    property real dragY: 0
    property int dropDesktopIndex: -1
    property Item _dragCard: null
    readonly property bool draggingWindow: dragCellId !== "" || dragWindowId !== ""
    readonly property bool compact: width < 1100
    readonly property real sideWidth: compact ? 112 : 170
    readonly property real inspectorWidth: compact ? 180 : 210
    readonly property real inset: compact ? 18 : 30
    readonly property real previewLeft: compact ? 150 : 228
    readonly property real previewTop: Math.min(174, height * 0.22)
    readonly property rect previewRect: Qt.rect(previewLeft, previewTop, Math.max(100, width - previewLeft - inspectorWidth - (compact ? 40 : 54)), Math.max(120, height - previewTop - Math.min(178, height * 0.2)))
    readonly property rect barRect: Qt.rect(Appearance.barInset, Appearance.bottom ? height - Appearance.barOffset - Appearance.barHeight : Appearance.barOffset, width - Appearance.barInset * 2, Appearance.barHeight)
    readonly property real footerY: {
        const defaultY = height - Math.min(130, height * 0.14);
        if (!scrolling)
            return defaultY;
        // The scrolling strip is an extra row below the preview. Keep the
        // keyboard legend below that row instead of letting it sit on top of
        // the card bottoms on shorter outputs.
        // 20 px below the cards of the window list, which end one ring room
        // above the end of the list.
        return Math.min(height - 32, Math.max(defaultY, windowList.y + windowList.height - Design.Metrics.focusOffset + 20));
    }
    readonly property bool scrolling: map && map.mode === 2
    readonly property string selectedApp: selectedWindow ? appName(selectedWindow.appId) : qsTr("No window selected")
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
    // The window list is one Tab stop: Tab and Backtab come back to it.
    focusPolicy: Qt.TabFocus
    // The Tab stop is a list of windows for a screen reader. The description
    // tells the title of the selected window.
    Accessible.role: Accessible.List
    Accessible.name: qsTr("Windows")
    Accessible.description: selectedWindow ? (selectedWindow.title || "") : ""
    opacity: progress
    onOpenChanged: {
        progress = open ? 1 : 0;
        _keyCursor = false;
        if (open) {
            refreshPreview();
            forceActiveFocus();
        } else {
            mapReveal.stop();
            cancelWindowDrag();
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
            refreshPreview();
            forceActiveFocus();
        }
    }
    onWindowsChanged: reconcile()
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
    // The windows of the last two clicks in the preview, "" for a click that placed a window.
    property var _mapClicks: ["", ""]
    property bool _clickInMap: false
    Timer {
        id: mapReveal
        interval: Application.styleHints.mouseDoubleClickInterval
        // The strip does not move under a button that is down.
        onTriggered: {
            if (previewMiniature.pressedCellId !== "")
                restart();
            else
                root.revealMapSelection();
        }
    }
    // A new map gives new windows, and onWindowsChanged checks the
    // selection then. A check here ran while the overview was made, before
    // the windows had a value.
    onMapChanged: {
        mapReveal.stop();
        cancelWindowDrag();
        if (map)
            map.refreshMenu();
    }
    // The map of the current workspace is one object, so a switch does not change it.
    onCurrentDesktopChanged: {
        mapReveal.stop();
        cancelWindowDrag();
    }
    Timer {
        id: release
        interval: Motion.reducedMotion ? 0 : 270
        onTriggered: root.released()
    }
    function refreshPreview() {
        if (open && map && typeof map.refreshGeometry === "function")
            map.refreshGeometry();
    }
    function refreshSurface() {
        if (surfaceEffects)
            surfaceEffects.setOverviewRegions(root, barRect, Qt.rect(0, 0, 0, 0), [], Appearance.radius);
    }
    function appName(id) {
        const name = String(id || "").replace(/\.desktop$/, "").split(".").pop();
        return name ? name.charAt(0).toUpperCase() + name.slice(1).replace(/[-_]/g, " ") : qsTr("Window");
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
    onVisualFocusChanged: {
        if (visualFocus)
            _keyCursor = true;
    }
    function _moveByKey(index) {
        _keyCursor = true;
        select(index);
    }
    function revealSelection() {
        if (!scrolling || selectedIndex < 0 || windowList.count <= selectedIndex)
            return;
        windowList.positionViewAtIndex(selectedIndex, ListView.Contain);
    }
    // The scrolling engine's lens is the desktop viewport. Selecting a card
    // outside it must pan that lens and reveal the card in the overview list.
    // Otherwise the selection points at a window the viewport cannot show.
    function revealMapSelection() {
        // The strip does not move behind a closed overview or under a drag.
        if (!open || draggingWindow || !scrolling || !map || selectedIndex < 0 || typeof map.scrollViewByPx !== "function")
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
        Qt.callLater(revealSelection);
    }
    function openSelected() {
        // The placement engine moves the strip to the window that opens.
        mapReveal.stop();
        if (map && selectedWindow)
            map.activateNavigationWindow(selectedId);
        closeRequested();
    }
    function desktopAtPoint(stageX, stageY) {
        if (!workspaceList.visible || root.desktopCount <= 0)
            return -1;
        const local = root.mapToItem(workspaceList, stageX, stageY);
        if (local.x < 0 || local.x > workspaceList.width || local.y < 0 || local.y > workspaceList.height)
            return -1;
        const idx = workspaceList.indexAt(local.x + workspaceList.contentX, local.y + workspaceList.contentY);
        if (idx < 0 || idx >= root.desktopCount)
            return -1;
        return idx;
    }
    function startWindowDrag(cellId, windowId, label, hue, stageX, stageY) {
        const cId = cellId ? String(cellId) : "";
        const wId = windowId ? String(windowId) : "";
        if (!cId && !wId)
            return;
        if (!wId && root.map && root.map.cells) {
            const cell = root.map.cells.find(c => String(c.id) === cId);
            if (!cell || !cell.occupied)
                return;
        }
        mapReveal.stop();
        dragCellId = cId;
        dragWindowId = wId;
        dragLabel = label ? String(label) : "";
        dragHue = hue || Appearance.accent;
        updateWindowDrag(stageX, stageY);
    }
    function updateWindowDrag(stageX, stageY) {
        if (!draggingWindow)
            return;
        dragX = stageX;
        dragY = stageY;
        const idx = desktopAtPoint(stageX, stageY);
        dropDesktopIndex = idx >= 0 && idx < root.desktopCount && idx !== root.currentDesktop ? idx : -1;
    }
    function cancelWindowDrag() {
        const card = _dragCard;
        _dragCard = null;
        dragCellId = "";
        dragWindowId = "";
        dragLabel = "";
        dropDesktopIndex = -1;
        if (card && typeof card.cancelDrag === "function")
            card.cancelDrag();
        if (typeof previewMiniature !== "undefined" && previewMiniature)
            previewMiniature.cancelDrag();
    }
    function moveDraggedWindowToDesktop(cellId, windowId, desktopIndex) {
        if (!root.map || desktopIndex < 0 || desktopIndex >= root.desktopCount || desktopIndex === root.currentDesktop)
            return false;
        const targetId = cellId ? String(cellId) : (windowId ? String(windowId) : "");
        if (!targetId)
            return false;
        if (typeof root.map.moveToDesktop === "function") {
            root.map.moveToDesktop(targetId, desktopIndex);
            return true;
        }
        if (windowId && typeof root.map.moveNavigationWindowToDesktop === "function") {
            root.map.moveNavigationWindowToDesktop(String(windowId), desktopIndex);
            return true;
        }
        return false;
    }
    function finishWindowDrag(stageX, stageY) {
        if (!draggingWindow || !open) {
            cancelWindowDrag();
            return false;
        }
        const cId = dragCellId;
        const wId = dragWindowId;
        const idx = desktopAtPoint(stageX, stageY);
        _dragCard = null;
        dragCellId = "";
        dragWindowId = "";
        dragLabel = "";
        dropDesktopIndex = -1;
        return moveDraggedWindowToDesktop(cId, wId, idx);
    }
    function modeName(mode) {
        return mode === 0 ? qsTr("Snapping") : mode === 1 ? qsTr("Tiling") : mode === 2 ? qsTr("Scrolling") : qsTr("Placement off");
    }
    Keys.onPressed: event => {
        switch (event.key) {
        case Qt.Key_Shift:
            if (previewMiniature._dragId !== "") {
                previewMiniature.setDragShift(true);
                break;
            }
            return;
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
        if (event.key === Qt.Key_Shift && previewMiniature._dragId !== "") {
            previewMiniature.setDragShift(false);
            event.accepted = true;
        }
    }

    // Dim the desktop behind the schematic Stage overview while keeping the
    // bar clear. The matching input region lets clicks reach the bar's own
    // layer surface.
    StageBackdrop {
        anchors.fill: parent
        bar: root.barRect
    }
    MouseArea {
        anchors.fill: parent
        onClicked: root.closeRequested()
    }
    Column {
        x: root.previewRect.x + 2
        y: root.previewRect.y - 72
        spacing: 8
        Text {
            objectName: "stage-title"
            readonly property string mode: root.modeName(root.map ? root.map.mode : -1).toUpperCase()
            text: root.hasCurrentDesktop ? qsTr("WORKSPACE %1 / %2").arg(String(root.currentDesktop + 1).padStart(2, "0")).arg(mode) : mode
            color: Appearance.muted
            font.family: Tokens.font_family_ui
            font.pixelSize: 9
            font.letterSpacing: 2
            font.weight: Design.Metrics.weightStrong
        }
        Text {
            objectName: "stage-workspace-name"
            visible: root.hasCurrentDesktop
            text: root.workspaces ? root.workspaces.activeName : ""
            color: Appearance.text
            font.family: Tokens.font_family_ui
            font.pixelSize: 28
            font.weight: Font.Medium
        }
    }
    Text {
        x: root.previewRect.x
        y: root.previewRect.y - 50
        width: root.previewRect.width - 4
        horizontalAlignment: Text.AlignRight
        visible: !root.compact
        text: qsTr("Click to select · Enter or double-click to open")
        color: Appearance.muted
        font.family: Tokens.font_family_ui
        font.pixelSize: 11
        font.weight: Design.Metrics.weightBody
    }
    Column {
        id: filmstripColumn
        readonly property real maxHeight: Math.max(0, root.height - y - 80)
        x: root.inset
        y: root.previewRect.y
        width: root.sideWidth
        spacing: Tokens.spacing_m

        ListView {
            id: workspaceList
            readonly property real cardHeight: root.compact ? 98 : 116
            readonly property real reservedBottom: addWorkspaceButton.visible ? addWorkspaceButton.implicitHeight + filmstripColumn.spacing : 0
            // Each cell holds the card and the room of its focus ring.
            readonly property real cellHeight: cardHeight + 2 * Design.Metrics.focusOffset
            readonly property real fullContentHeight: count > 0 ? count * cellHeight + (count - 1) * spacing : 0
            // The list reaches out by the room of a ring on each side, so a
            // card keeps the width of the column and its ring shows whole.
            x: -Design.Metrics.focusOffset
            width: filmstripColumn.width + 2 * Design.Metrics.focusOffset
            height: Math.min(fullContentHeight, Math.max(0, filmstripColumn.maxHeight - reservedBottom))
            visible: count > 0
            clip: true
            // 14 px between the cards.
            spacing: 14 - 2 * Design.Metrics.focusOffset
            model: root.workspaces ? root.workspaces.model : null
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: AbstractButton {
                id: workspace
                required property int index
                required property string name
                required property string workspaceId
                required property bool isActive
                required property bool canRemove
                // The factory returns the shared live map for the current desktop.
                // Re-resolve every card when that desktop changes.
                readonly property var map: root.currentDesktop >= 0 && root.mapFor ? root.mapFor(index) : null
                readonly property bool dropTarget: root.draggingWindow && workspace.index !== root.currentDesktop && root.dropDesktopIndex === workspace.index
                readonly property bool inViewport: workspace.y + workspace.height > workspaceList.contentY && workspace.y < workspaceList.contentY + workspaceList.height
                objectName: "stage-workspace-" + index
                width: workspaceList.width
                height: workspaceList.cellHeight
                // The background is the card, after the room of its ring.
                topInset: Design.Metrics.focusOffset
                bottomInset: Design.Metrics.focusOffset
                leftInset: Design.Metrics.focusOffset
                rightInset: Design.Metrics.focusOffset
                padding: Tokens.spacing_m + Design.Metrics.focusOffset
                hoverEnabled: true
                Accessible.role: Accessible.Button
                Accessible.name: name
                Keys.onReturnPressed: event => {
                    event.accepted = true;
                    if (!event.isAutoRepeat && enabled)
                        click();
                }
                Keys.onEnterPressed: event => {
                    event.accepted = true;
                    if (!event.isAutoRepeat && enabled)
                        click();
                }
                onClicked: {
                    if (root.workspaces && typeof root.workspaces.switchTo === "function")
                        root.workspaces.switchTo(workspaceId);
                }
                background: Rectangle {
                    radius: Appearance.radius * 0.7
                    color: workspace.dropTarget ? Qt.tint(Appearance.surface, Qt.alpha(Appearance.accent, StateLayer.dragged)) : Appearance.surface
                    border.width: workspace.dropTarget ? 2 : 1
                    border.color: workspace.dropTarget ? Spectrum.target : workspace.isActive ? Appearance.accent : Appearance.outline
                    Behavior on border.color {
                        ColorAnimation {
                            duration: Motion.duration_enter
                            easing: Motion.enter
                        }
                    }
                    HoverCover {
                        objectName: "stageWorkspaceHover"
                        radius: parent.radius
                        // A click on the active workspace changes nothing.
                        shown: workspace.enabled && workspace.hovered && !workspace.isActive && !root.draggingWindow
                    }
                    // The state border stays, and keyboard focus is the ring outside it.
                    Design.FocusRing {
                        target: workspace
                        around: parent.radius
                    }
                }
                contentItem: ColumnLayout {
                    spacing: 9
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 5
                        clip: true
                        color: Appearance.recess
                        RoundClip {
                            anchors.fill: parent
                            radius: parent.radius
                            active: workspaceOutputThumb.hasFrame
                            WindowThumbnail {
                                id: workspaceOutputThumb
                                objectName: "stage-workspace-output-thumbnail-" + workspace.index
                                anchors.fill: parent
                                screenName: workspace.isActive ? root.activeScreenName : ""
                                active: root.open && root.visible && workspace.isActive && workspace.inViewport && screenName !== ""
                                visible: active
                                fillMode: WindowThumbnail.PreserveAspectCrop
                            }
                        }
                        PlacementMiniature {
                            anchors.fill: parent
                            anchors.margins: 3
                            ground: Appearance.recess
                            model: workspace.map
                            interactive: false
                            visible: !workspaceOutputThumb.hasFrame
                        }
                    }
                    RowLayout {
                        spacing: 9
                        Text {
                            text: String(workspace.index + 1).padStart(2, "0")
                            font.family: Tokens.font_family_ui
                            font.pixelSize: 11
                            font.weight: Design.Metrics.weightBody
                            color: Appearance.muted
                        }
                        Text {
                            Layout.fillWidth: true
                            text: workspace.name
                            font.family: Tokens.font_family_ui
                            font.pixelSize: 11
                            font.weight: Design.Metrics.weightBody
                            color: workspace.isActive ? Appearance.text : Appearance.muted
                            elide: Text.ElideRight
                        }
                        Text {
                            text: workspace.map ? workspace.map.windows.length : ""
                            font.family: Tokens.font_family_ui
                            font.pixelSize: 11
                            font.weight: Design.Metrics.weightBody
                            color: Appearance.muted
                        }
                    }
                }
                AbstractButton {
                    id: removeWorkspaceButton
                    objectName: "stage-remove-workspace-" + workspace.index
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.margins: Tokens.spacing_xs
                    z: 2
                    width: Design.Metrics.targetMin
                    height: Design.Metrics.targetMin
                    visible: workspace.canRemove
                    enabled: workspace.canRemove && !root.draggingWindow
                    opacity: root.draggingWindow ? 0 : ((removeWorkspaceButton.enabled && removeWorkspaceButton.hovered) || removeWorkspaceButton.visualFocus || workspace.hovered ? 1 : 0.72)
                    hoverEnabled: true
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Remove %1").arg(workspace.name)
                    Keys.onReturnPressed: event => {
                        event.accepted = true;
                        if (!event.isAutoRepeat && enabled)
                            click();
                    }
                    Keys.onEnterPressed: event => {
                        event.accepted = true;
                        if (!event.isAutoRepeat && enabled)
                            click();
                    }
                    onClicked: {
                        if (root.workspaces && typeof root.workspaces.removeWorkspace === "function")
                            root.workspaces.removeWorkspace(workspace.workspaceId);
                    }
                    background: Rectangle {
                        radius: Design.Metrics.radiusInner
                        color: removeWorkspaceButton.down ? Qt.tint(Appearance.surface, Qt.alpha(Design.Theme.danger, StateLayer.pressed)) : removeWorkspaceButton.enabled && removeWorkspaceButton.hovered ? Qt.tint(Appearance.surface, Qt.alpha(Design.Theme.danger, StateLayer.hover)) : Qt.alpha(Appearance.surface, 0.85)
                        border.width: Design.Metrics.lineWidth
                        border.color: (removeWorkspaceButton.enabled && removeWorkspaceButton.hovered) || removeWorkspaceButton.down ? Qt.alpha(Design.Theme.danger, 0.6) : Appearance.outline
                        Design.FocusRing {
                            target: removeWorkspaceButton
                            around: parent.radius
                        }
                    }
                    contentItem: Item {
                        Design.Icon {
                            anchors.centerIn: parent
                            name: "close"
                            size: Design.Metrics.iconSmall - Tokens.spacing_xs
                            color: (removeWorkspaceButton.enabled && removeWorkspaceButton.hovered) || removeWorkspaceButton.down ? Design.Theme.danger : Appearance.muted
                        }
                    }
                }
            }
        }

        AbstractButton {
            id: addWorkspaceButton
            objectName: "stage-add-workspace"
            width: filmstripColumn.width
            implicitHeight: Design.Metrics.fieldHeight
            horizontalPadding: Tokens.spacing_s
            visible: Boolean(root.workspaces && root.workspaces.canCreateWorkspace)
            enabled: visible && !root.draggingWindow
            opacity: Design.Theme.disabledOpacity(addWorkspaceButton)
            hoverEnabled: true
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("New workspace")
            Keys.onReturnPressed: event => {
                event.accepted = true;
                if (!event.isAutoRepeat && enabled)
                    click();
            }
            Keys.onEnterPressed: event => {
                event.accepted = true;
                if (!event.isAutoRepeat && enabled)
                    click();
            }
            onClicked: {
                if (root.workspaces && typeof root.workspaces.createWorkspace === "function")
                    root.workspaces.createWorkspace();
            }
            background: Rectangle {
                radius: Appearance.radius * 0.7
                color: addWorkspaceButton.down ? Qt.tint(Appearance.surface, Qt.alpha(Appearance.accent, StateLayer.pressed)) : addWorkspaceButton.enabled && addWorkspaceButton.hovered ? Qt.tint(Appearance.surface, Qt.alpha(Appearance.text, StateLayer.hover)) : Appearance.surface
                border.width: Design.Metrics.lineWidth
                border.color: addWorkspaceButton.enabled && addWorkspaceButton.hovered ? Appearance.accent : Appearance.outline
                Behavior on border.color {
                    ColorAnimation {
                        duration: Motion.duration_enter
                        easing: Motion.enter
                    }
                }
                Design.FocusRing {
                    target: addWorkspaceButton
                    around: parent.radius
                }
            }
            contentItem: RowLayout {
                id: addWorkspaceRow
                spacing: Tokens.spacing_xs
                Item {
                    Layout.fillWidth: true
                }
                Design.Icon {
                    id: addWorkspaceIcon
                    name: "plus"
                    size: Design.Metrics.iconSmall
                    color: (addWorkspaceButton.enabled && addWorkspaceButton.hovered) || addWorkspaceButton.visualFocus ? Appearance.text : Appearance.muted
                }
                Text {
                    Layout.maximumWidth: Math.max(0, addWorkspaceButton.availableWidth - addWorkspaceIcon.implicitWidth - addWorkspaceRow.spacing)
                    text: root.compact ? qsTr("New") : qsTr("New workspace")
                    textFormat: Text.PlainText
                    color: (addWorkspaceButton.enabled && addWorkspaceButton.hovered) || addWorkspaceButton.visualFocus ? Appearance.text : Appearance.muted
                    font.family: Tokens.font_family_ui
                    font.pixelSize: Tokens.font_size_label_s
                    font.weight: Tokens.font_weight_medium
                    elide: Text.ElideRight
                }
                Item {
                    Layout.fillWidth: true
                }
            }
        }
    }
    Item {
        x: root.previewRect.x
        y: root.previewRect.y
        width: root.previewRect.width
        height: root.previewRect.height
        clip: true
        // A touch also comes as a click of the mouse. On a cell it stays here, or the area
        // behind the overview would take it and close the overview.
        MouseArea {
            anchors.fill: parent
            onPressed: mouse => mouse.accepted = previewMiniature._cellAt(mouse.x, mouse.y, "") !== ""
        }
        PlacementMiniature {
            id: previewMiniature
            objectName: "stage-preview-miniature"
            anchors.fill: parent
            // The dimmed backdrop of the stage is the recess.
            ground: Appearance.recess
            model: root.map
            interactive: true
            labels: true
            livePreviews: root.open && root.visible
            showDragGhost: false
            onCellClicked: id => {
                const cell = root.map ? root.map.cells.find(c => c.id === id) : null;
                root._mapClicks = [root._mapClicks[1], cell && cell.windowId ? cell.windowId : ""];
                if (cell && cell.windowId) {
                    root._keyCursor = false;
                    root._clickInMap = true;
                    root.selectedId = cell.windowId;
                    root._clickInMap = false;
                } else if (root.selectedWindow && root.map)
                    root.map.placeNavigationWindowInZone(root.selectedId, id);
                else if (root.map)
                    root.map.activate(id);
            }
            // A first click on an empty zone puts the selected window there, and does not open it.
            onCellDoubleClicked: {
                const [first, second] = root._mapClicks;
                if (second !== "" && first === second && second === root.selectedId)
                    root.openSelected();
            }
            onCellMoved: (fromId, toId) => {
                if (root.map && typeof root.map.moveCell === "function")
                    root.map.moveCell(fromId, toId);
            }
            onCellTabbed: (fromId, toId) => {
                if (root.map && typeof root.map.tabCell === "function")
                    root.map.tabCell(fromId, toId);
            }
            onCellDragStarted: (id, x, y) => {
                const cells = root.map && root.map.cells ? root.map.cells : [];
                const cellIndex = cells.findIndex(c => c && String(c.id) === id);
                const cell = cellIndex >= 0 ? cells[cellIndex] : null;
                if (!cell || !cell.occupied)
                    return;
                const p = previewMiniature.mapToItem(root, x, y);
                const hue = Appearance.windowColor(cell.colorIndex >= 0 ? cell.colorIndex : cellIndex);
                root.startWindowDrag(id, cell.windowId || "", cell.title || root.appName(cell.appId), hue, p.x, p.y);
            }
            onCellDragMoved: (id, x, y) => {
                const p = previewMiniature.mapToItem(root, x, y);
                root.updateWindowDrag(p.x, p.y);
            }
            onCellDragEnded: (id, x, y, committed) => {
                if (!committed) {
                    root.cancelWindowDrag();
                    return;
                }
                const p = previewMiniature.mapToItem(root, x, y);
                root.finishWindowDrag(p.x, p.y);
            }
        }
    }
    ShellSurface {
        objectName: "stage-inspector-surface"
        x: root.width - root.inspectorWidth - root.inset + (root.compact ? 0 : 2)
        y: root.previewRect.y
        width: root.inspectorWidth
        height: Math.min(inspector.implicitHeight + 40, root.height - y - 80)
        railT: 0.82
        Flickable {
            id: inspectorView
            objectName: "stage-inspector"
            anchors.fill: parent
            // The clip reaches one ring room past the controls at the sides
            // and the end, so the focus ring of a control at an edge shows
            // whole. The controls keep their places, 20 px in.
            anchors.margins: 20 - Design.Metrics.focusOffset
            anchors.topMargin: 20
            contentWidth: width
            contentHeight: inspector.implicitHeight + Design.Metrics.focusOffset
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            // Outside the Flickable, which would put the bar at the edge of
            // the clip. The bar stays at the edge of the controls.
            ScrollBar.vertical: ScrollBar {
                objectName: "stage-inspector-scroll-bar"
                parent: inspectorView.parent
                anchors.top: inspectorView.top
                anchors.bottom: inspectorView.bottom
                anchors.right: inspectorView.right
                anchors.rightMargin: Design.Metrics.focusOffset
                anchors.bottomMargin: Design.Metrics.focusOffset
            }
            ColumnLayout {
                id: inspector
                x: Design.Metrics.focusOffset
                width: parent.width - 2 * Design.Metrics.focusOffset
                spacing: 0
                Text {
                    text: qsTr("THIS WORKSPACE")
                    color: Appearance.muted
                    font.family: Tokens.font_family_ui
                    font.pixelSize: 9
                    font.letterSpacing: 2
                    font.weight: Design.Metrics.weightStrong
                }
                Text {
                    Layout.topMargin: 8
                    text: qsTr("Shape the space")
                    color: Appearance.text
                    font.family: Tokens.font_family_ui
                    font.pixelSize: 15
                    font.weight: Font.Medium
                }
                Text {
                    Layout.topMargin: 18
                    text: qsTr("Placement")
                    color: Appearance.muted
                    font.family: Tokens.font_family_ui
                    font.pixelSize: 10
                    font.weight: Design.Metrics.weightBody
                }
                Style.ComboBox {
                    objectName: "stage-placement"
                    font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                    Layout.fillWidth: true
                    Layout.topMargin: 8
                    model: [qsTr("Snapping"), qsTr("Tiling"), qsTr("Scrolling")]
                    currentIndex: root.map ? root.map.mode : -1
                    displayText: currentIndex < 0 ? qsTr("Off") : currentText
                    Accessible.name: qsTr("Placement")
                    onActivated: root.map.setPlacementMode(currentIndex)
                }
                Text {
                    Layout.fillWidth: true
                    Layout.topMargin: 20
                    text: root.map && root.map.mode === 0 ? qsTr("Place windows into the zones you choose.") : root.scrolling ? qsTr("Windows flow across an open strip. Scroll to find your place.") : qsTr("A main window with a supporting stack.")
                    color: Appearance.muted
                    font.family: Tokens.font_family_ui
                    font.pixelSize: 11
                    font.weight: Design.Metrics.weightBody
                    lineHeightMode: Text.FixedHeight
                    lineHeight: 17.6
                    wrapMode: Text.WordWrap
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: 17
                    Layout.bottomMargin: 17
                    height: 1
                    color: Appearance.outline
                }
                Text {
                    text: qsTr("SELECTED WINDOW")
                    color: Appearance.muted
                    font.family: Tokens.font_family_ui
                    font.pixelSize: 9
                    font.weight: Design.Metrics.weightBody
                    font.letterSpacing: 0.8
                }
                Text {
                    Layout.fillWidth: true
                    Layout.topMargin: 12
                    text: root.selectedApp
                    color: Appearance.text
                    font.family: Tokens.font_family_ui
                    font.pixelSize: 12
                    font.weight: Design.Metrics.weightBody
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    Layout.topMargin: 7
                    text: root.selectedWindow ? root.selectedWindow.title || "" : ""
                    color: Appearance.muted
                    font.family: Tokens.font_family_ui
                    font.pixelSize: 10
                    font.weight: Design.Metrics.weightBody
                    elide: Text.ElideRight
                }
                ColumnLayout {
                    objectName: "stage-move-section"
                    visible: root.desktopCount > 0
                    Layout.fillWidth: true
                    spacing: 0
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.topMargin: 17
                        Layout.bottomMargin: 17
                        height: 1
                        color: Appearance.outline
                    }
                    Text {
                        text: qsTr("MOVE TO WORKSPACE")
                        color: Appearance.muted
                        font.family: Tokens.font_family_ui
                        font.pixelSize: 9
                        font.weight: Design.Metrics.weightBody
                        font.letterSpacing: 0.8
                    }
                    Flow {
                        Layout.fillWidth: true
                        Layout.topMargin: 12
                        spacing: 7
                        Repeater {
                            model: root.desktopCount
                            Design.PushButton {
                                required property int index
                                objectName: "stage-move-" + index
                                width: 50
                                height: 34
                                horizontalPadding: 0
                                text: String(index + 1).padStart(2, "0")
                                font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                                Accessible.name: qsTr("Move to workspace %1").arg(index + 1)
                                enabled: !!root.selectedWindow && index !== root.currentDesktop
                                onClicked: root.map.moveNavigationWindowToDesktop(root.selectedId, index)
                            }
                        }
                    }
                }
                Rectangle {
                    visible: root.map && root.map.mode === 0
                    Layout.fillWidth: true
                    Layout.topMargin: 17
                    Layout.bottomMargin: 17
                    height: 1
                    color: Appearance.outline
                }
                Text {
                    visible: root.map && root.map.mode === 0
                    text: qsTr("PLACE IN ZONE")
                    color: Appearance.muted
                    font.family: Tokens.font_family_ui
                    font.pixelSize: 9
                    font.weight: Design.Metrics.weightBody
                    font.letterSpacing: 0.8
                }
                Flow {
                    visible: root.map && root.map.mode === 0
                    Layout.fillWidth: true
                    Layout.topMargin: 12
                    spacing: 7
                    Repeater {
                        model: root.map && root.map.mode === 0 ? root.map.cells : []
                        Design.PushButton {
                            required property var modelData
                            width: 36
                            height: 34
                            objectName: "stage-zone-" + modelData.zoneNumber
                            // The button has the width of a number with two digits.
                            horizontalPadding: 0
                            text: String(modelData.zoneNumber)
                            font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                            Accessible.name: qsTr("Place selected window in zone %1").arg(modelData.zoneNumber)
                            enabled: !!root.selectedWindow
                            onClicked: root.map.placeNavigationWindowInZone(root.selectedId, modelData.id)
                        }
                    }
                }
            }
        }
    }
    ListView {
        id: windowList
        objectName: "stage-window-list"
        onWidthChanged: Qt.callLater(root.reconcile)
        // The list reaches one ring room past the cards on each side, so the
        // cards keep their places: 8 px below the preview, 48 px high.
        x: root.previewRect.x - Design.Metrics.focusOffset
        y: root.previewRect.y + root.previewRect.height + 8 - Design.Metrics.focusOffset
        width: root.previewRect.width + 2 * Design.Metrics.focusOffset
        height: 48 + 2 * Design.Metrics.focusOffset
        visible: root.scrolling
        orientation: ListView.Horizontal
        // 8 px between the cards: each cell holds the room of a ring.
        spacing: 8 - 2 * Design.Metrics.focusOffset
        clip: true
        keyNavigationEnabled: false
        // ScrollBar and WheelHandler scroll this strip so horizontal card drags
        // toward the desktop filmstrip are not stolen by Flickable panning.
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        model: root.windows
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
            required property var modelData
            required property int index
            ringRoom: Design.Metrics.focusOffset
            width: Math.max(150, Math.min(220, root.previewRect.width)) + 2 * ringRoom
            height: windowList.height
            focusPolicy: Qt.NoFocus
            row: true
            windowInfo: modelData
            iconName: modelData.iconName || ""
            colorIndex: modelData.colorIndex >= 0 ? modelData.colorIndex : index
            // The selection is the cursor of the keyboard after an arrow
            // key, and a selection with no ring otherwise.
            cursor: root._cursorShown && root.selectedId === modelData.windowId
            selected: !root._cursorShown && root.selectedId === modelData.windowId
            draggable: !!(modelData.windowId || modelData.id)
            onClicked: {
                root._keyCursor = false;
                root.select(index);
                root.forceActiveFocus();
            }
            onDoubleClicked: root.openSelected()
            onDragStarted: (localX, localY) => {
                const p = windowCard.mapToItem(root, localX, localY);
                root._dragCard = windowCard;
                root.startWindowDrag(modelData.id || "", modelData.windowId || "", modelData.title || root.appName(modelData.appId), windowCard.hue, p.x, p.y);
            }
            onDragMoved: (localX, localY) => {
                const p = windowCard.mapToItem(root, localX, localY);
                root.updateWindowDrag(p.x, p.y);
            }
            onDragFinished: (localX, localY) => {
                const p = windowCard.mapToItem(root, localX, localY);
                root.finishWindowDrag(p.x, p.y);
            }
            onDragCanceled: root.cancelWindowDrag()
        }
    }
    Item {
        objectName: "stage-footer"
        x: root.previewRect.x + 2
        y: root.footerY
        width: root.previewRect.width - 4
        height: 20
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Keycap {
                text: "←"
            }
            Keycap {
                text: "→"
            }
            Text {
                text: qsTr("Select window")
                color: Appearance.muted
                font.family: Tokens.font_family_ui
                font.pixelSize: 11
                font.weight: Design.Metrics.weightBody
                anchors.verticalCenter: parent.verticalCenter
            }
            Keycap {
                text: "Enter"
            }
            Text {
                text: qsTr("Open")
                color: Appearance.muted
                font.family: Tokens.font_family_ui
                font.pixelSize: 11
                font.weight: Design.Metrics.weightBody
                anchors.verticalCenter: parent.verticalCenter
            }
            Keycap {
                text: "Esc"
            }
            Text {
                text: qsTr("Return")
                color: Appearance.muted
                font.family: Tokens.font_family_ui
                font.pixelSize: 11
                font.weight: Design.Metrics.weightBody
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Design.PushButton {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: !root.compact
            text: qsTr("Return to desktop")
            font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
            flat: true
            onClicked: root.closeRequested()
        }
    }
    Rectangle {
        id: dragGhost
        objectName: "stage-drag-ghost"
        visible: root.draggingWindow
        z: 50
        width: Math.min(200, Math.max(88, dragGhostLabel.implicitWidth + Tokens.spacing_m * 2))
        height: 32
        x: root.dragX - width / 2
        y: root.dragY - height / 2
        radius: Tokens.radius_s
        color: Qt.tint(Appearance.card, Qt.alpha(previewMiniature.dropAsTab ? Appearance.accent : root.dragHue, StateLayer.dragged))
        border.width: previewMiniature.dropAsTab ? 2 : 1
        border.color: previewMiniature.dropAsTab ? Appearance.accent : root.dropDesktopIndex >= 0 ? Spectrum.target : root.dragHue
        opacity: 0.92
        Text {
            id: dragGhostLabel
            anchors.fill: parent
            anchors.leftMargin: Tokens.spacing_m
            anchors.rightMargin: Tokens.spacing_m
            text: previewMiniature.dropAsTab ? qsTr("Add %1 as tab").arg(root.dragLabel || qsTr("Window")) : (root.dragLabel || qsTr("Window"))
            textFormat: Text.PlainText
            color: Appearance.text
            font.family: Tokens.font_family_ui
            font.pixelSize: Tokens.font_size_label_s
            font.weight: Design.Metrics.weightBody
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }
    }
}
