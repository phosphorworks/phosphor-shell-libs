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
    readonly property var _layouts: _menu.filter(entry => entry.kind !== "verb")
    readonly property var _actions: _menu.filter(entry => entry.kind === "verb")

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
    Keys.onEscapePressed: root.closeRequested(true)

    function _focusPage() {
        // The back button has a name for a screen reader. PanelHeader has no name for it. The focus chain does not lead
        // to it when the pane loads before the bar has opened the panel, because no item is visible then.
        if (menuFocused)
            (Array.from(header.children).find(item => item.iconName === "back") ?? header).forceActiveFocus();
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

    readonly property Item _choice: wideChoice.item ?? narrowChoice.item
    // Not before a refusal from an earlier choice is cleared.
    property bool _tellsRefusal: false

    component Placement: PlacementChoice {
        objectName: "map-pane-placement"
        map: root.map
    }

    component MenuRow: Design.ListRow {
        required property var modelData

        objectName: "map-pane-menu-choice"
        text: modelData.kind === "verb" ? root.verbLabel(modelData.id) : modelData.name || modelData.id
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
                active: root._wide
                visible: active
                sourceComponent: Placement {}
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

            active: !root._wide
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
                    if (item === refusalMessage)
                        root._choice?.forceActiveFocus(button.visualFocus ? Qt.TabFocusReason : Qt.OtherFocusReason);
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

                    Repeater {
                        model: root._layouts

                        MenuRow {}
                    }
                }
            }

            // A mode with no layouts and no actions, or a mode whose layouts the user deleted.
            Design.EmptyState {
                visible: root._layouts.length === 0 && (root.map?.mode !== 2 || root._actions.length === 0)
                width: parent.width
                iconName: "zones"
                text: qsTr("No layouts")
            }

            Item {
                visible: root._actions.length > 0 && (root._layouts.length > 0 || root.map?.mode !== 2)
                width: parent.width
                height: 2 * Design.Metrics.space8 + Design.Metrics.lineWidth

                Line {
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            Repeater {
                model: root._actions

                MenuRow {}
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

        // The workspaces. The current one has the selected color, as in the stage.
        // The room of the focus ring takes no space from the panel. A compositor can give no list of them.
        Item {
            visible: desktops.count > 0
            width: parent.width
            height: desktops.height - 2 * desktops.room

            ListView {
                id: desktops

                // The room of a focus ring around each workspace, inside the clip.
                readonly property real room: Design.Metrics.focusOffset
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
                interactive: contentWidth > width - 2 * room + 1
                boundsBehavior: Flickable.StopAtBounds
                model: root.workspaces ? root.workspaces.model : null
                onCountChanged: Qt.callLater(showCurrent)
                Component.onCompleted: Qt.callLater(showCurrent)

                function showCurrent() {
                    if (root.facts.current >= 0)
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
                        Qt.callLater(desktops.showCurrent);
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
                    readonly property bool isTarget: navigator.draggedId !== "" && navigator.dropDesktop === index && !isActive

                    width: Math.max(96, desktops.shared)
                    height: desktops.height

                    T.AbstractButton {
                        id: space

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
                        onClicked: root.workspaces.switchTo(cell.workspaceId)
                        onActiveFocusChanged: if (activeFocus)
                            desktops.show(cell.index)

                        Accessible.name: [root.facts.rows[cell.index]?.name || qsTr("Workspace %1").arg(cell.index + 1), qsTr("%n window(s)", "", windowCount)].join(", ")
                        Accessible.description: cell.isActive ? qsTr("Current workspace") : urgent ? qsTr("Needs attention, goes to this workspace") : qsTr("Goes to this workspace")
                        Accessible.selected: cell.isActive

                        contentItem: Column {
                            spacing: Design.Metrics.space4

                            Design.LayoutPreview {
                                objectName: "desktop-picture"
                                width: parent.width
                                height: 56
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
                }
            }
        }
    }
}
