// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

// The apps that run in the background. A press on an app shows its menu as a
// page of the same panel. A badge shows an app that needs the user. When there
// are more apps than the grid shows, the last cell opens the full grid.
FocusScope {
    id: root

    property real railT: 0.8
    property bool inDrawer: false
    property Item sourceWidget: null
    property string initialMenuKey: ""
    // A host that keeps the panel changes it for each request, so that a request for the same menu shows it again.
    property int openRevision: 0
    property string initialPage: "overflow"
    property string selectedKey: initialMenuKey
    // The panel opened with the menu of one app, from the bar.
    property bool directMenu: initialMenuKey.length > 0
    property bool settingsOpen: initialPage === "settings"
    property bool expanded: false
    // The cells of the grid before the user opens it.
    property int limit: 9
    readonly property var selectedEntry: TrayModel.lookup(selectedKey)
    readonly property bool hasMenu: !!selectedEntry.instanceKey
    readonly property bool _onGrid: !hasMenu && !settingsOpen
    readonly property var shownItems: sourceWidget ? sourceWidget.shownItems : TrayModel.barItems
    readonly property var barKeys: shownItems.map(entry => entry.instanceKey)
    readonly property var overflowItems: TrayModel.items.filter(entry => entry.visibility !== "hidden" && !barKeys.includes(entry.instanceKey))
    readonly property bool _folded: !expanded && overflowItems.length > limit
    readonly property var _cells: _folded ? overflowItems.slice(0, limit - 1) : overflowItems
    readonly property var _rest: _folded ? overflowItems.slice(limit - 1) : []
    readonly property int columns: Math.min(3, Math.max(1, overflowItems.length))
    readonly property real maximumHeight: Math.max(240, (Screen.height || 900) - Appearance.barHeight - 72)
    signal closeRequested
    // The focus reason of the page that shows. The panel opens with the reason
    // of the press in the bar.
    property int _reason: Qt.OtherFocusReason
    property bool _ready: false

    function _takeReason(): void {
        root._reason = sourceWidget?.openReason ?? Qt.OtherFocusReason;
        if (sourceWidget)
            sourceWidget.openReason = Qt.OtherFocusReason;
    }

    implicitWidth: Math.min(Math.max(1, (Screen.width || 1440) - 48), settingsOpen ? 480 : Math.max(columns * 92 + 2 * Design.Metrics.pad, hasMenu ? 280 : 0))
    implicitHeight: Math.min(maximumHeight, _onGrid ? scroller.implicitHeight : (page.item?.implicitHeight ?? 0))
    focus: true
    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    onInitialMenuKeyChanged: root._showInitialMenu()
    onOpenRevisionChanged: if (initialMenuKey && (settingsOpen || selectedKey !== initialMenuKey))
        root._showInitialMenu()
    function _showInitialMenu(): void {
        if (root._ready)
            root._takeReason();
        root.selectedKey = initialMenuKey;
        root.directMenu = initialMenuKey.length > 0;
        if (directMenu)
            root.settingsOpen = false;
    }
    onSelectedEntryChanged: if (selectedKey && !selectedEntry.instanceKey) {
        if (directMenu)
            closeRequested();
        else
            root._showGrid(root._reason);
    }
    Component.onCompleted: {
        // The first key can come before the widget.
        root._ready = true;
        root._takeReason();
        if (directMenu && !hasMenu)
            closeRequested();
        else if (_onGrid)
            Qt.callLater(root.focusEntry, "", root._reason);
    }

    function closeMenu(): void {
        if (directMenu) {
            closeRequested();
            return;
        }
        root._showGrid(watch.reason);
    }
    function _showGrid(reason: int): void {
        const previous = selectedKey;
        selectedKey = "";
        Qt.callLater(root.focusEntry, previous, reason);
    }
    function showSettings(open: bool): void {
        root._reason = watch.reason;
        selectedKey = "";
        directMenu = false;
        settingsOpen = open;
        if (!open)
            Qt.callLater(root.focusEntry, "", root._reason);
    }
    // `context` is a request for the menu, not a press on the app.
    function openMenu(entry, anchor: Item, context: bool): void {
        if (entry.menuPath && entry.menuPath !== "/") {
            root._reason = watch.reason;
            selectedKey = entry.instanceKey;
            return;
        }
        // An app that sends no menu can draw one of its own.
        const point = anchor.mapToGlobal(anchor.width / 2, anchor.height / 2);
        if (context || entry.itemIsMenu)
            openNativeMenu(entry, point);
        else
            openApp(entry, point);
    }
    function openNativeMenu(entry, point): void {
        const win = root.Window.window;
        closeRequested();
        Qt.callLater(() => TrayModel.context(entry, point, win));
    }
    function openApp(entry, point): void {
        const win = root.Window.window;
        closeRequested();
        Qt.callLater(() => TrayModel.primary(entry, point, win));
    }
    function focusCell(index: int, reason: int): void {
        const last = tiles.count - (_folded ? 0 : 1);
        const at = Math.max(0, Math.min(last, index));
        const cell = at < tiles.count ? tiles.itemAt(at) : _folded ? more : empty;
        if (cell)
            cell.forceActiveFocus(reason);
    }
    // Focuses the cell of an app, or the first cell.
    function focusEntry(key: string, reason: int): void {
        if (!_onGrid)
            return;
        const index = _cells.findIndex(entry => entry.instanceKey === key);
        focusCell(Math.max(0, index), reason);
    }

    Keys.onEscapePressed: event => {
        if (settingsOpen)
            showSettings(false);
        else
            closeRequested();
        event.accepted = true;
    }
    Keys.onPressed: event => {
        const step = {
            [Qt.Key_Left]: root.LayoutMirroring.enabled ? 1 : -1,
            [Qt.Key_Right]: root.LayoutMirroring.enabled ? -1 : 1,
            [Qt.Key_Up]: -columns,
            [Qt.Key_Down]: columns
        }[event.key];
        if (!_onGrid || step === undefined)
            return;
        let at = more.activeFocus ? tiles.count : 0;
        for (let i = 0; i < tiles.count; ++i) {
            if (tiles.itemAt(i).activeFocus)
                at = i;
        }
        focusCell(at + step, Qt.TabFocusReason);
        event.accepted = true;
    }

    ShellSurface {
        anchors.fill: parent
        visible: !root.inDrawer
        railT: root.railT
    }

    PanelScroll {
        id: scroller

        objectName: "trayScroll"
        anchors.fill: parent
        visible: root._onGrid

        Grid {
            id: grid

            readonly property real cell: parent.width / columns

            objectName: "trayGrid"
            width: parent.width
            columns: root.columns
            visible: root.overflowItems.length > 0

            KeyedRepeater {
                id: tiles

                entries: root._cells
                keyOf: entry => entry.instanceKey
                fallback: empty

                TrayTile {
                    id: tile

                    required property string key
                    readonly property var modelData: tiles.entryOf(key)

                    width: grid.cell
                    entry: modelData
                    onClicked: root.openMenu(modelData, tile, false)
                    onContextRequested: root.openMenu(modelData, tile, true)
                    onSecondaryRequested: TrayModel.secondary(modelData, mapToGlobal(width / 2, height / 2), tile.Window.window)
                }
            }
            TrayTile {
                id: more

                width: grid.cell
                visible: root._folded
                more: root._rest.length
                attention: root._rest.some(entry => entry.attention)
                onClicked: {
                    const next = tiles.count;
                    root.expanded = true;
                    Qt.callLater(root.focusCell, next, watch.reason);
                }
            }
        }

        // No app is in the overflow. The one dim icon opens the settings, for
        // an app that is in the bar or hidden.
        Design.IconButton {
            id: empty

            objectName: "trayEmpty"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: root.overflowItems.length === 0
            implicitWidth: Design.Metrics.rowHeight
            implicitHeight: Design.Metrics.rowHeight
            iconName: "tray"
            iconSize: Design.Metrics.iconLarge
            opacity: Design.Theme.disabled
            text: qsTr("No other background apps. Open the tray settings.")
            onClicked: root.showSettings(true)
        }
    }

    PointerWatch {
        id: watch
    }

    Loader {
        id: page

        anchors.fill: parent
        active: !root._onGrid
        focus: active
        sourceComponent: root.settingsOpen ? settings : menu
    }
    Component {
        id: settings

        TraySettings {
            openReason: root._reason
            onBackRequested: root.showSettings(false)
        }
    }
    Component {
        id: menu

        TrayMenu {
            objectName: "trayMenu"
            entry: root.selectedEntry
            direct: root.directMenu
            openReason: root._reason
            onCloseMenuRequested: root.closeMenu()
            onCloseRequested: root.closeRequested()
            onSettingsRequested: root.showSettings(true)
            onOpenRequested: (entry, point) => root.openApp(entry, point)
            onNativeMenuRequested: (entry, point) => root.openNativeMenu(entry, point)
        }
    }
}
