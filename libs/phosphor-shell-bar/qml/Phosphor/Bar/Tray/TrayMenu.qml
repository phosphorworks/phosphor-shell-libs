// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Service.Sni
import Phosphor.Widgets

// The menu of one app, as a page of the tray panel. A submenu is the next
// page: the header has its name, and "back" goes to the menu above it. The
// menu ends with the switch that puts the app in the bar.
QuickDetailFrame {
    id: root

    required property var entry
    // The panel opened with this menu, so no page is above it.
    property bool direct: false
    // The focus reason for the first row of the menu.
    property int rowReason: openReason
    property var path: []
    property bool failed: false
    property bool pendingFocus: true
    property bool ready: false
    property bool loaded: false
    property int pictures: 0
    readonly property string menuSource: (entry.dbusService || "") + "|" + (entry.menuPath || "")
    signal closeMenuRequested
    signal openRequested(var entry, var point)
    signal nativeMenuRequested(var entry, var point)
    signal settingsRequested

    embedded: true
    title: path.length ? path[path.length - 1].title : TrayModel.title(entry)
    canGoBack: !direct || path.length > 0
    onBackRequested: root.back()

    function back(): void {
        if (!path.length) {
            root.closeMenuRequested();
            return;
        }
        const stack = path.slice();
        stack.pop();
        path = stack;
        rowReason = focusReason;
        pendingFocus = true;
        menuModel.rootId = stack.length ? stack[stack.length - 1].id : 0;
    }
    // It reads `itemVisible` of the model and not `visible` of the row. The menu can load before the bar has opened the
    // panel, and then no row is visible.
    function navigate(from: int, direction: int, reason: int): void {
        for (let step = 1; step <= rows.count; ++step) {
            const row = rows.itemAt((from + direction * step + rows.count * 2) % rows.count);
            if (row && row.model.itemVisible && row.actionable) {
                row.focusButton(reason);
                return;
            }
        }
    }
    function activate(row: int, menuId: int, title: string, submenu: bool, toggle: bool): void {
        if (submenu) {
            const id = menuModel.aboutToShowSubmenu(row);
            if (id < 0)
                return;
            path = path.concat([
                {
                    id: id,
                    title: title
                }
            ]);
            rowReason = focusReason;
            pendingFocus = true;
            menuModel.rootId = id;
        } else {
            root.entry.item.clickMenuEntry(menuId, root.Window.window);
            if (!toggle)
                root.closeRequested();
        }
    }
    function syncSource(): void {
        menuModel.aboutToHide();
        path = [];
        failed = false;
        loaded = false;
        pendingFocus = true;
        menuModel.service = entry.dbusService || "";
        menuModel.path = entry.menuPath || "";
        menuModel.rootId = 0;
        menuModel.aboutToShow();
        menuModel.refresh();
    }
    onMenuSourceChanged: {
        if (!ready)
            return;
        rowReason = openReason;
        syncSource();
    }
    Component.onCompleted: {
        ready = true;
        syncSource();
    }
    Component.onDestruction: menuModel.aboutToHide()
    Keys.onLeftPressed: event => {
        if (root.canGoBack)
            root.back();
        event.accepted = true;
    }

    DBusMenuModel {
        id: menuModel

        objectName: "trayMenuModel"
        onLoaded: {
            root.failed = false;
            root.loaded = true;
            if (root.pendingFocus)
                focusTimer.restart();
        }
        onLoadFailed: {
            root.failed = true;
            root.pendingFocus = false;
        }
    }
    Timer {
        id: focusTimer

        interval: 0
        onTriggered: {
            root.navigate(-1, 1, root.rowReason);
            root.pendingFocus = false;
        }
    }

    headerAction: Component {
        Row {
            spacing: Design.Metrics.space4

            Design.IconButton {
                objectName: "trayOpenApp"
                visible: !root.entry.itemIsMenu && !root.path.length
                iconName: "external"
                text: qsTr("Open %1").arg(TrayModel.title(root.entry))
                onClicked: root.openRequested(root.entry, mapToGlobal(width / 2, height / 2))
            }
            Design.IconButton {
                objectName: "trayArrange"
                visible: !root.path.length
                iconName: "tune"
                text: qsTr("Tray settings")
                onClicked: root.settingsRequested()
            }
        }
    }

    // The model keeps the rows of the page above when a submenu does not come.
    Column {
        width: parent.width
        visible: !root.failed

        Repeater {
            id: rows

            model: menuModel

            delegate: Item {
                id: row

                required property int index
                required property var model
                readonly property bool separator: model.itemType === "separator"
                readonly property bool actionable: model.itemEnabled && !separator
                readonly property bool pictured: model.itemVisible && !!model.iconUrl
                readonly property bool opens: model.childrenDisplay === "submenu"

                width: parent.width
                height: !model.itemVisible ? 0 : separator ? Design.Metrics.space10 : button.implicitHeight
                visible: model.itemVisible

                function focusButton(reason: int): void {
                    button.forceActiveFocus(reason);
                }

                property bool _counted: false
                function count(value: bool): void {
                    if (value === _counted)
                        return;
                    _counted = value;
                    root.pictures += value ? 1 : -1;
                }
                onPicturedChanged: count(pictured)
                Component.onCompleted: count(pictured)
                Component.onDestruction: count(false)

                Rectangle {
                    visible: row.separator
                    x: Design.Metrics.padRow
                    width: parent.width - 2 * x
                    anchors.verticalCenter: parent.verticalCenter
                    height: Design.Metrics.lineWidth
                    color: Design.Theme.line
                }
                TrayMenuRow {
                    id: button

                    objectName: "trayMenuItem-" + row.model.menuId
                    visible: !row.separator
                    enabled: row.model.itemEnabled
                    text: row.model.label
                    picture: row.pictured ? row.model.iconImage : undefined
                    mask: row.model.iconIsMask
                    pictures: root.pictures > 0
                    shortcutText: row.model.shortcut || ""
                    opens: row.opens
                    toggle: row.model.toggleType || ""
                    toggleState: row.model.toggleState
                    onClicked: root.activate(row.index, row.model.menuId, row.model.label, row.opens, !!row.model.toggleType)
                    Keys.onDownPressed: root.navigate(row.index, 1, Qt.TabFocusReason)
                    Keys.onUpPressed: root.navigate(row.index, -1, Qt.TabFocusReason)
                    Keys.onRightPressed: if (row.opens)
                        clicked()
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                            root.navigate(event.key === Qt.Key_Home ? -1 : 0, event.key === Qt.Key_Home ? 1 : -1, Qt.TabFocusReason);
                            event.accepted = true;
                        }
                    }
                }
            }
        }
    }

    Item {
        objectName: "trayMenuLoading"
        width: parent.width
        height: Design.Metrics.rowHeight
        visible: !root.failed && !root.loaded && menuModel.count === 0
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("The menu loads.")

        Design.Spinner {
            anchors.centerIn: parent
            size: Design.Metrics.iconLarge
        }
    }
    PanelDim {
        objectName: "trayMenuEmpty"
        visible: !root.failed && root.loaded && menuModel.count === 0
        icon: "more"
        text: qsTr("The app has no actions.")
    }
    PanelMessage {
        objectName: "trayMenuFailed"
        kind: "error"
        text: root.failed ? qsTr("The app did not send its menu.") : ""

        Design.PushButton {
            objectName: "trayMenuRetry"
            text: qsTr("Try again")
            onClicked: {
                root.rowReason = root.focusReason;
                root.syncSource();
            }
        }
    }
    // Some apps draw a menu of their own.
    PanelRow {
        objectName: "trayMenuNative"
        visible: root.failed
        icon: "external"
        text: qsTr("Open the menu that the app draws")
        onClicked: root.nativeMenuRequested(root.entry, root.mapToGlobal(root.width / 2, 0))
    }

    Design.SettingRow {
        visible: !root.path.length
        text: qsTr("Show in the bar")

        DetailSwitch {
            objectName: "trayPinned"
            on: root.entry.visibility === "pinned"
            Accessible.name: qsTr("Show in the bar")
            onClicked: TrayModel.setVisibility(root.entry.preferenceKey, on ? "auto" : "pinned")
        }
    }
}
