// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Widgets

// The window map: the windows of a workspace in their positions, and the workspaces below them.
//
// The layout chip of the bar opens this panel. A press on a window gives it the focus and closes the
// panel. A drag moves a window to a zone or to a workspace. The other button of the chip opens the
// page of the layouts and the actions. The owner sets the page with `menuFocused`, and sets it to false
// after `windowsRequested`.
//
// The pen button gives the current workspace a new name, and F2 the workspace with the focus. Both are there only when
// `workspaces.canRenameWorkspace` is true.
FocusScope {
    id: root

    property var map: null
    property var workspaces: null
    property var mapFor: null
    property string screenName: ""
    property bool menuFocused: false
    // False hides the button of the overview.
    property bool overviewAvailable: true
    property QtObject appsModel: typeof AppRegistry !== "undefined" ? AppRegistry : null
    property WorkspaceFacts facts: WorkspaceFacts {
        screenName: root.screenName
        entries: root.workspaces?.entries ?? []
        mapFor: index => root.mapFor ? root.mapFor(index) : null
    }

    readonly property bool _wide: width >= 480
    readonly property var _row: facts.rows[facts.current] ?? null
    readonly property var _menu: Array.from(map?.menuModel ?? [])
    readonly property var _layouts: _menu.filter(entry => entry.kind !== "verb" && entry.kind !== "modeAction")
    readonly property var _actions: _menu.filter(entry => entry.kind === "verb" || entry.kind === "modeAction")
    // It has a name for a screen reader. PanelHeader has no name for it.
    readonly property Item _backButton: Array.from(header.children).find(item => item.iconName === "back") ?? null
    readonly property bool _hasModeChoice: {
        if (root.map?.modesKnown !== true)
            return true;
        return Array.from(root.map.availableModes ?? []).some(entry => {
            if (!entry)
                return false;
            const id = String(entry.id ?? "").trim().toLowerCase();
            return id !== "" && id !== "off" && id !== "none";
        });
    }
    readonly property string _modeId: facts.kindOf(facts.modeOf(root.map))
    readonly property bool _expectsLayouts: {
        const support = String(root.map?.modeDescriptor?.layoutSupport ?? "");
        if (support !== "")
            return support === "placement";
        return _modeId === "snapping" || _modeId === "autotile";
    }

    signal closeRequested(bool restoreFocus)
    // The user goes back to the windows from the page of the layouts.
    signal windowsRequested
    signal overviewRequested

    implicitWidth: 640
    implicitHeight: view.implicitHeight
    focus: true

    Component.onCompleted: {
        if (map) {
            map.refreshMenu();
            // A refusal from before belongs to a choice that the user does not see.
            map.clearModeFault?.();
        }
        _tellsRefusal = true;
        _focusPage();
    }
    // Later, when the back button shows. An item that does not show takes no focus.
    onMenuFocusedChanged: Qt.callLater(_focusPage)
    on_HasModeChoiceChanged: if (!_hasModeChoice && root.activeFocus) {
        const focused = root.Window.activeFocusItem;
        if (!focused || focused === root || _isInside(focused, wideChoice) || _isInside(focused, narrowChoice) || (root._choice && _isInside(focused, root._choice)))
            Qt.callLater(_focusPage);
    }
    Keys.onEscapePressed: root.closeRequested(true)

    function _isInside(item: Item, ancestor: Item): bool {
        for (let current = item; current; current = current.parent) {
            if (current === ancestor)
                return true;
        }
        return false;
    }

    function _menuKey(entry: var): string {
        return JSON.stringify([entry.kind, entry.id]);
    }
    function _focusPage() {
        // The focus chain does not lead to the back button when the pane loads before the bar has opened the panel,
        // because no item is visible then.
        if (menuFocused)
            (root._backButton ?? header).forceActiveFocus();
        else
            navigator.forceActiveFocus();
    }
    function _floatingOf(index: int, map: var): var {
        return facts.floatingWindows(index, map, Qt.rect(root.Screen.virtualX, root.Screen.virtualY, root.Screen.width, root.Screen.height));
    }

    function verbLabel(id: string): string {
        switch (id) {
        case "editLayout":
            return qsTr("Edit layout");
        case "snapAll":
            return qsTr("Snap all windows");
        case "retile":
            return qsTr("Retile");
        case "promoteToMaster":
            return qsTr("Promote to master");
        case "toggleMaximizeColumn":
            return qsTr("Maximize column");
        default:
            return id;
        }
    }

    readonly property bool _canRename: workspaces?.canRenameWorkspace === true
    // The workspace whose name the user edits. The list makes its items again when a name changes, so the text is here.
    property string _renamedId: ""
    property string _renamedText: ""
    property string _nameBefore: ""
    // The selection of the field, from its anchor to the cursor. Below 0, the field is new and selects the whole name.
    property int _renamedAnchor: -1
    property int _renamedCursor: -1
    property string _renameFault: ""
    property bool _renameWaits: false
    // Most answers come at once, and then no spinner shows.
    property bool _showsRenameWait: false
    property Item _nameField: null
    // The user is in the field, or was there when the focus left the pane. A control of the pane ends this.
    property bool _isInField: false
    readonly property bool _holdsField: _renamedId !== "" && _isInField
    // The workspace that has the focus, or gets it back after the edit, with a ring after a key. A list that makes its
    // items again gives them the focus from here.
    property string _focusedId: ""
    property int _backReason: Qt.OtherFocusReason
    property bool _isGivingFocusBack: false
    // Where the user was last in the pane, outside the field: the id of a workspace, or another control. The focus can
    // go away and come back there, with another window or a new list. That is no move of the user.
    property var _lastPlace: null

    on_CanRenameChanged: if (!_canRename)
        endRename()
    on_RenameWaitsChanged: _showsRenameWait = false

    Timer {
        interval: 300
        running: root._renameWaits
        onTriggered: root._showsRenameWait = true
    }

    function beginRename(index: int, byKey: bool): void {
        const entry = workspaces?.entries[index];
        // The user still has to see the answer of the request before.
        if (!_canRename || !entry || _renameWaits)
            return;
        endRename(false);
        const reason = byKey ? Qt.TabFocusReason : Qt.OtherFocusReason;
        _renamedAnchor = -1;
        _renamedCursor = -1;
        _renamedText = entry.name;
        _nameBefore = entry.name;
        // The field takes the keys only from the list. So a new list takes them from no other control.
        desktops.forceActiveFocus(Qt.OtherFocusReason);
        // The list gave the focus to the workspace that had it last. That is no choice of the user.
        _focusedId = "";
        _backReason = reason;
        _isInField = true;
        _lastPlace = null;
        _renamedId = entry.id;
        desktops.show(index);
    }
    function finishRename(): void {
        if (_renameWaits)
            return;
        const entry = Array.from(workspaces.entries).find(entry => entry.id === _renamedId);
        const name = _renamedText.trim();
        if (!entry || _renamedText === _nameBefore || entry.name === name) {
            endRename();
            return;
        }
        _renameFault = "";
        // The answer can come during the call.
        _renameWaits = true;
        if (!workspaces.renameWorkspace(_renamedId, name)) {
            _renameWaits = false;
            _renameFault = qsTr("This workspace cannot get a new name.");
        }
    }
    function endRename(givesFocusBack = true): void {
        if (givesFocusBack && _holdsField)
            _focusedId = _renamedId;
        _isInField = false;
        _renamedId = "";
        _renameFault = "";
        _renameWaits = false;
    }
    // Another control of the pane has the focus. A menu of the field or another window does not end the edit.
    function _followFocus(): void {
        const focused = root.Window.activeFocusItem;
        if (!focused)
            return;
        // The list or the bare item of a workspace has the focus while the list makes its items again, or when the
        // user comes back after that.
        if (focused === desktops || focused.parent === desktops.contentItem) {
            Qt.callLater(_takeFocusBack);
            return;
        }
        if (focused === _nameField) {
            _isInField = true;
            _lastPlace = null;
            // The list does not scroll now.
            Qt.callLater(desktops.showCurrent);
            return;
        }
        let place = focused;
        for (let item = focused; item; item = item.parent) {
            if (item.parent === desktops.contentItem)
                place = item.workspaceId;
            if (item !== root)
                continue;
            if (place === _lastPlace)
                return;
            _lastPlace = place;
            _isInField = false;
            // The current workspace gets the focus of one that is gone. That is no move of the user.
            if (_isGivingFocusBack)
                return;
            // The answer still has to show.
            if (_renamedId !== "" && !_renameWaits)
                Qt.callLater(_endRenameWithoutFocus);
            return;
        }
    }
    function _endRenameWithoutFocus(): void {
        if (_renamedId !== "" && !_renameWaits && !_isInField)
            endRename(false);
    }
    function _takeFocusBack(): void {
        if (!desktops.activeFocus)
            return;
        if (_holdsField) {
            _nameField?.forceActiveFocus(Qt.OtherFocusReason);
            return;
        }
        if (_focusedId === "")
            return;
        // The current workspace gets the focus of one that is gone.
        const index = Array.from(workspaces?.entries ?? []).findIndex(entry => entry.id === _focusedId);
        _giveFocusBack(desktops.itemAtIndex(index >= 0 ? index : facts.current)?.choice);
    }
    function _giveFocusBack(choice: Item): void {
        _isGivingFocusBack = true;
        choice?.forceActiveFocus(_backReason);
        _isGivingFocusBack = false;
    }
    function _followEntries(): void {
        if (_renamedId !== "" && !Array.from(workspaces?.entries ?? []).some(entry => entry.id === _renamedId))
            endRename();
        desktops.forceLayout();
        _takeFocusBack();
    }

    Connections {
        target: root.Window.window

        function onActiveFocusItemChanged(): void {
            // The window gives up its focus also while this pane goes away.
            root?._followFocus();
        }
    }

    Connections {
        target: root.workspaces
        ignoreUnknownSignals: true

        function onEntriesChanged(): void {
            Qt.callLater(root._followEntries);
        }

        function onRenameFinished(id: string, error: string): void {
            if (id !== root._renamedId || !root._renameWaits)
                return;
            root._renameWaits = false;
            if (error === "")
                root.endRename();
            else
                root._renameFault = error;
        }
    }

    readonly property Item _choice: wideChoice.item ?? narrowChoice.item
    // Not before a refusal from an earlier choice is cleared.
    property bool _tellsRefusal: false

    component Placement: PlacementChoice {
        objectName: "map-pane-placement"
        map: root.map
        onVisibleChanged: if (!visible && root.visible && activeFocus)
            root._focusPage()
    }

    component MenuRow: Design.ListRow {
        required property string key
        required property var modelData
        readonly property Item control: children[0]

        objectName: "map-pane-menu-choice"
        text: modelData.kind === "verb" ? root.verbLabel(modelData.id) : modelData.kind === "modeAction" ? (modelData.name || root.verbLabel(modelData.id)) : (modelData.name || modelData.id)
        selected: modelData.current === true
        onClicked: {
            root.map.applyMenuChoice(modelData.kind, modelData.id);
            root.windowsRequested();
        }
    }

    component Line: Rectangle {
        width: parent.width
        height: Design.Metrics.lineWidth
        color: Design.Theme.line
    }

    PanelScroll {
        id: view

        objectName: "map-pane-view"
        still: navigator.draggedId !== ""
        anchors.fill: parent
        topPad: Design.Metrics.space8
        spacing: Design.Metrics.gapLoose

        Design.PanelHeader {
            id: header

            objectName: "map-pane-header"
            width: parent.width
            text: root.menuFocused ? qsTr("Layout") : root._row?.name || qsTr("Windows")
            canGoBack: root.menuFocused
            onBack: root.windowsRequested()

            Loader {
                id: wideChoice

                anchors.verticalCenter: parent.verticalCenter
                active: root._wide && root._hasModeChoice
                visible: active
                sourceComponent: Placement {}
            }

            Design.IconButton {
                objectName: "map-pane-rename"
                anchors.verticalCenter: parent.verticalCenter
                visible: root._canRename && root.facts.current >= 0
                onVisibleChanged: if (!(root._canRename && root.facts.current >= 0) && activeFocus)
                    root._focusPage()
                iconName: "edit"
                text: qsTr("Rename the workspace")
                Accessible.description: qsTr("Opens a field for the name of the current workspace")
                onClicked: root.beginRename(root.facts.current, visualFocus)
            }

            Design.IconButton {
                objectName: "map-pane-overview"
                anchors.verticalCenter: parent.verticalCenter
                visible: root.overviewAvailable
                // An item that does not show keeps the focus and its keys.
                onVisibleChanged: if (!root.overviewAvailable && activeFocus)
                    root._focusPage()
                iconName: "grid"
                text: qsTr("Open the overview")
                Accessible.description: qsTr("Shows all workspaces on the full screen")
                onClicked: root.overviewRequested()
            }

            Design.IconButton {
                objectName: "map-pane-close"
                anchors.verticalCenter: parent.verticalCenter
                iconName: "close"
                text: qsTr("Close")
                Accessible.description: qsTr("The Escape key closes the window map too")
                onClicked: root.closeRequested(true)
            }
        }

        // A narrow panel has no room for the modes beside the name.
        Loader {
            id: narrowChoice

            active: !root._wide && root._hasModeChoice
            visible: active
            sourceComponent: Placement {}
        }

        PanelMessage {
            id: refusalMessage

            objectName: "map-pane-refusal"
            kind: "error"
            text: root._tellsRefusal ? root._choice?.refusal ?? "" : ""
            dismissable: true
            onDismissed: root.map.clearModeFault()
            // An item that does not show keeps the focus. The message can also go because the desktop changed.
            onVisibleChanged: {
                const button = Window.activeFocusItem;
                for (let item = text === "" ? button : null; item; item = item.parent) {
                    if (item === refusalMessage) {
                        if (root._choice && root._choice.visible)
                            root._choice.forceActiveFocus(button.visualFocus ? Qt.TabFocusReason : Qt.OtherFocusReason);
                        else
                            root._focusPage();
                        return;
                    }
                }
            }
        }

        // The layouts and the actions of the mode.
        Column {
            objectName: "map-pane-menu"
            visible: root.menuFocused
            width: parent.width

            // A long list scrolls, and the actions stay in view.
            Item {
                visible: root._layouts.length > 0
                width: parent.width
                height: Math.min(8, root._layouts.length) * Design.Metrics.listRowHeight

                PanelScroll {
                    // The room of a focus ring above and below the rows, inside the clip.
                    readonly property real room: Design.Metrics.focusOffset

                    objectName: "map-pane-layouts"
                    x: -pad
                    y: -room
                    width: parent.width + 2 * pad
                    height: parent.height + 2 * room
                    topPad: room
                    bottomPad: room
                    spacing: 0

                    KeyedRepeater {
                        id: layouts

                        entries: root._layouts
                        keyOf: root._menuKey
                        fallback: root._backButton

                        MenuRow {
                            modelData: layouts.entryOf(key)
                        }
                    }
                }
            }

            // A mode with no layouts and no actions, or a mode whose layouts the user deleted.
            Design.EmptyState {
                visible: root._layouts.length === 0 && (root._expectsLayouts || root._actions.length === 0)
                width: parent.width
                iconName: "zones"
                text: qsTr("No layouts")
            }

            Item {
                visible: root._actions.length > 0 && (root._layouts.length > 0 || root._expectsLayouts)
                width: parent.width
                height: 2 * Design.Metrics.space8 + Design.Metrics.lineWidth

                Line {
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            KeyedRepeater {
                id: actions

                entries: root._actions
                keyOf: root._menuKey
                fallback: root._backButton

                MenuRow {
                    modelData: actions.entryOf(key)
                }
            }
        }

        WorkspaceNavigator {
            id: navigator

            objectName: "map-pane-navigator"
            width: parent.width
            visible: !root.menuFocused
            map: root.map
            appsModel: root.appsModel
            floating: root._floatingOf(root.facts.current, root.map)
            minimized: root.facts.minimizedWindows(root.facts.current)
            viewport: view
            dropDesktop: {
                if (draggedId === "" || !view.contains(navigator.mapToItem(view, dragPoint)))
                    return -1;
                const point = navigator.mapToItem(desktops, dragPoint);
                return desktops.contains(point) ? desktops.indexAt(point.x + desktops.contentX, point.y + desktops.contentY) : -1;
            }
            onActivated: root.closeRequested(false)
            onWindowRequested: windowId => {
                const live = root.facts.live;
                if (live && typeof live.focusWindow === "function")
                    live.focusWindow(windowId);
            }
        }

        Line {
            objectName: "map-pane-desktops-line"
            visible: desktops.count > 0
        }

        // The workspaces. The current one has the selected color.
        // The room of the focus ring takes no space from the panel. A compositor can give no list of them.
        Item {
            visible: desktops.count > 0
            width: parent.width
            height: desktops.height - 2 * desktops.room

            ListView {
                id: desktops

                // The room of a focus ring around each workspace, inside the clip.
                readonly property real room: Design.Metrics.focusOffset
                // The part of a picture that the field and its distance to the windows take.
                readonly property real fieldOverlap: Design.Metrics.controlHeight + 2 * Design.Metrics.space4 - (Design.Metrics.space6 + Design.Metrics.lineCaption + Design.Metrics.space4)
                readonly property real shared: (width - 2 * room - (count - 1) * spacing) / Math.max(1, count)

                objectName: "map-pane-desktops"
                x: -room
                y: -room
                width: parent.width + 2 * room
                height: 2 * room + 2 * Design.Metrics.space6 + 56 + Design.Metrics.space4 + Design.Metrics.lineCaption
                leftMargin: room
                rightMargin: room
                orientation: ListView.Horizontal
                spacing: Design.Metrics.gap
                clip: true
                // The field stays in view.
                interactive: contentWidth > width - 2 * room + 1 && !root._holdsField
                boundsBehavior: Flickable.StopAtBounds
                // A current item of the list takes the focus from the field each time that the items are new. A new model
                // makes the first item the current one, so the field or the workspace takes the focus back.
                currentIndex: -1
                // A model that resets keeps the focus in the list, and its new items take it.
                onModelChanged: {
                    currentIndex = -1;
                    root._takeFocusBack();
                }
                keyNavigationEnabled: false
                model: root.workspaces ? root.workspaces.model : null
                onCountChanged: Qt.callLater(showCurrent)
                Component.onCompleted: Qt.callLater(showCurrent)

                function showCurrent() {
                    const id = root._holdsField ? root._renamedId : activeFocus ? root._focusedId : "";
                    const index = Array.from(root.workspaces?.entries ?? []).findIndex(entry => entry.id === id);
                    const shown = index >= 0 ? index : root.facts.current;
                    if (shown >= 0)
                        show(shown);
                }
                // Another current workspace comes into view also when the focus is on an old one.
                function showNewCurrent() {
                    if (!root._holdsField && root.facts.current >= 0)
                        show(root.facts.current);
                }
                // positionViewAtIndex stops at the edge of the workspace, which cuts its focus ring.
                function show(index: int) {
                    positionViewAtIndex(index, ListView.Contain);
                    const item = itemAtIndex(index);
                    if (item)
                        contentX = Math.max(item.x + item.width + room - width, Math.min(item.x - room, contentX));
                }

                Connections {
                    target: root.facts

                    function onCurrentChanged() {
                        Qt.callLater(desktops.showNewCurrent);
                    }
                }

                WheelHandler {
                    enabled: desktops.interactive
                    acceptedDevices: PointerDevice.Mouse
                    onWheel: event => {
                        const least = desktops.originX - desktops.leftMargin;
                        const most = Math.max(least, desktops.originX + desktops.contentWidth + desktops.rightMargin - desktops.width);
                        desktops.contentX = Math.max(least, Math.min(most, desktops.contentX - (event.angleDelta.x || event.angleDelta.y) / 2));
                    }
                }

                delegate: Item {
                    id: cell

                    required property int index
                    required property string name
                    required property string workspaceId
                    required property bool isActive
                    readonly property alias choice: space
                    readonly property bool isTarget: navigator.draggedId !== "" && navigator.dropDesktop === index && !isActive

                    width: Math.max(96, desktops.shared)
                    height: desktops.height

                    T.AbstractButton {
                        id: space
                        Keys.forwardTo: Design.HeldKeys

                        readonly property var map: cell.isActive ? root.map : root.mapFor ? root.mapFor(cell.index) : null
                        readonly property var floating: root._floatingOf(cell.index, map)
                        readonly property var minimized: root.facts.minimizedWindows(cell.index)
                        // The number of the windows. In some modes the map does not have the floating ones.
                        readonly property int windowCount: cell.isActive ? navigator.windows.length : navigator.windowsOf(map, floating, minimized).length

                        // The current workspace shows its urgent window itself.
                        readonly property bool urgent: !cell.isActive && root.facts.rows[cell.index]?.urgent === true

                        objectName: "desktop-choice"
                        y: desktops.room
                        width: parent.width
                        height: parent.height - 2 * desktops.room
                        padding: Design.Metrics.space6
                        hoverEnabled: true
                        onClicked: {
                            if (!root._renameWaits)
                                root.endRename(false);
                            root.workspaces.switchTo(cell.workspaceId);
                        }
                        Keys.onPressed: event => {
                            if (event.key === Qt.Key_F2 && root._canRename) {
                                event.accepted = true;
                                root.beginRename(cell.index, true);
                            }
                        }
                        onActiveFocusChanged: if (activeFocus) {
                            // The user can scroll to a workspace that gets its focus back.
                            if (!root._isGivingFocusBack)
                                desktops.show(cell.index);
                            root._focusedId = cell.workspaceId;
                            root._backReason = visualFocus ? Qt.TabFocusReason : Qt.OtherFocusReason;
                        }

                        Accessible.name: [root.facts.rows[cell.index]?.name || qsTr("Workspace %1").arg(cell.index + 1), qsTr("%n window(s)", "", windowCount)].join(", ")
                        Accessible.description: cell.isActive ? qsTr("Current workspace") : urgent ? qsTr("Needs attention, goes to this workspace") : qsTr("Goes to this workspace")
                        Accessible.selected: cell.isActive

                        contentItem: Column {
                            spacing: Design.Metrics.space4

                            Item {
                                width: parent.width
                                height: 56

                                Design.LayoutPreview {
                                    objectName: "desktop-picture"
                                    width: parent.width
                                    // The windows end above the field, and the workspace keeps its height.
                                    height: parent.height - (editor.active ? desktops.fieldOverlap : 0)
                                    Accessible.ignored: true
                                    windows: navigator.pictureOf(space.map, space.floating, space.minimized, cell.isActive ? navigator.selectedId : "")
                                    art: AppIcon {
                                        source: parent.window?.source ?? ""
                                    }

                                    WindowDragCard {
                                        objectName: "desktop-drag-card"
                                        anchors.centerIn: parent
                                        visible: cell.isTarget
                                        room: parent.width - Design.Metrics.space16
                                        text: navigator.draggedWindow ? navigator.titleOf(navigator.draggedWindow) : ""
                                        iconSource: navigator.draggedWindow ? navigator.iconOf(navigator.draggedWindow) : ""
                                    }
                                }
                            }

                            Text {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                text: root.facts.rows[cell.index]?.name || String(cell.index + 1)
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: cell.isActive ? Design.Theme.text : Design.Theme.muted
                                font.family: Design.Metrics.fontUi
                                font.pixelSize: Design.Metrics.textCaption
                                font.weight: cell.isActive ? Design.Metrics.weightStrong : Design.Metrics.weightBody
                            }
                        }

                        background: Rectangle {
                            radius: Design.Metrics.radiusCard
                            // The color of a target covers this one only in part.
                            color: cell.isActive ? Design.Theme.selected : (space.enabled && space.hovered) && !cell.isTarget ? Design.Theme.hover : Design.Theme.card

                            Behavior on color {
                                Design.Tint {}
                            }

                            Design.ZoneFrame {
                                objectName: "desktop-drop"
                                anchors.fill: parent
                                visible: cell.isTarget
                                active: true
                                Accessible.ignored: true
                            }

                            Design.FocusRing {
                                objectName: "desktop-choice-focus-ring"
                                target: space
                                around: parent.radius
                            }
                        }

                        // Above the picture.
                        Design.Badge {
                            objectName: "desktop-urgent"
                            z: 1
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: Design.Metrics.space4
                            visible: space.urgent
                        }
                    }

                    // The field for the name, on the lower edge of the picture.
                    Loader {
                        id: editor

                        z: 1
                        active: root._renamedId === cell.workspaceId && root._renamedId !== ""
                        anchors.left: space.left
                        anchors.right: space.right
                        anchors.bottom: space.bottom
                        anchors.margins: Design.Metrics.space4
                        onActiveChanged: if (!active && root._focusedId === cell.workspaceId && desktops.activeFocus)
                            root._giveFocusBack(space)
                        // The focus comes back after the end of the edit.
                        onActiveFocusChanged: if (activeFocus && !item)
                            Qt.callLater(root._takeFocusBack)
                        sourceComponent: Design.InputField {
                            property bool isReady: false

                            objectName: "desktop-name-field"
                            implicitHeight: Design.Metrics.controlHeight
                            leftPadding: Design.Metrics.space8
                            rightPadding: Design.Metrics.space8 + (root._showsRenameWait ? spinner.width + Design.Metrics.space4 : 0)
                            font.pixelSize: Design.Metrics.textLabel
                            placeholderText: qsTr("Name")
                            readOnly: root._renameWaits
                            Accessible.name: qsTr("Workspace name")
                            Accessible.description: root._showsRenameWait ? qsTr("Saving the name") : root._renameFault
                            // The selection stays when the list takes the focus from the field that goes away.
                            persistentSelection: true
                            onTextEdited: {
                                root._renamedText = text;
                                root._renameFault = "";
                                // An edit that ends at the old position does not tell of it.
                                keepSelection();
                            }
                            onCursorPositionChanged: keepSelection()
                            onSelectedTextChanged: keepSelection()
                            onAccepted: root.finishRename()
                            Keys.onEscapePressed: if (!root._renameWaits)
                                root.endRename()
                            Component.onCompleted: {
                                root._nameField = this;
                                text = root._renamedText;
                                if (desktops.activeFocus && root._isInField)
                                    forceActiveFocus(Qt.OtherFocusReason);
                                // A list that changes makes the field again. The user goes on at the same position.
                                if (root._renamedCursor < 0)
                                    selectAll();
                                else
                                    select(root._renamedAnchor, root._renamedCursor);
                                isReady = true;
                                keepSelection();
                            }

                            Design.Spinner {
                                id: spinner

                                objectName: "desktop-name-wait"
                                anchors.right: parent.right
                                anchors.rightMargin: Design.Metrics.space8
                                anchors.verticalCenter: parent.verticalCenter
                                visible: root._showsRenameWait
                            }

                            function keepSelection(): void {
                                if (!isReady)
                                    return;
                                root._renamedCursor = cursorPosition;
                                root._renamedAnchor = selectedText === "" ? cursorPosition : cursorPosition === selectionStart ? selectionEnd : selectionStart;
                            }
                        }
                    }
                    // A new name makes the items of the list again, and the focus goes with the old one.
                    Component.onCompleted: if (root._focusedId === workspaceId && desktops.activeFocus && !root._holdsField)
                        root._giveFocusBack(space)
                }
            }
        }

        PanelMessage {
            id: fault
            property bool isNew: false

            objectName: "map-pane-rename-fault"
            kind: "error"
            text: root._renameFault
            // The focus stays in the field, so the message comes into view here.
            onVisibleChanged: {
                isNew = visible;
                come();
            }

            // During a drag, the rows of the pane do not move. The user sees each message once.
            function come(): void {
                if (!isNew || view.still)
                    return;
                isNew = false;
                Qt.callLater(view.reveal, this);
            }

            Connections {
                target: view

                function onStillChanged(): void {
                    fault.come();
                }
            }
        }
    }
}
