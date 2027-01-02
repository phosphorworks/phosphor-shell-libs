// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtCore
import QtQuick
import QtQuick.Window
import Phosphor.Design as Design
import Phosphor.Shell
import Phosphor.Theme

// Standalone layer-shell dock surface hosting Design.Dock and its fused
// AppWindowsPanel / AppOverflowPanel drawer on the configured screen edge.
PanelWindow {
    id: panel

    property QtObject appsModel: typeof AppRegistry !== "undefined" ? AppRegistry : null
    property string openAppId: ""
    property bool moreOpen: false
    property bool locked: false

    readonly property string _dockEdge: Appearance.dockEdge
    readonly property bool _vertical: _dockEdge === "left" || _dockEdge === "right"
    readonly property int _iconSize: Appearance.dockIconSize
    readonly property int _dockThickness: Math.round(_iconSize + _iconSize * (_vertical ? 0.64 : 0.46)) + 2 * Design.Metrics.space8 + 2 * Design.Metrics.space10
    readonly property bool _panelOpen: openAppId !== "" || moreOpen
    readonly property real _usableWidth: Math.max(120, (panel._vertical ? panel.width - panel._dockThickness : panel.width) - 2 * Design.Metrics.pad)
    readonly property real _usableHeight: Math.max(80, (panel._vertical ? panel.height : panel.height - panel._dockThickness) - 2 * Design.Metrics.pad)
    readonly property bool _shouldHide: {
        if (panel._panelOpen || dockHover.hovered)
            return false;
        if (Appearance.dockAutoHide === "always")
            return true;
        if (Appearance.dockAutoHide === "dodge")
            return appsModel ? appsModel.hasActiveWindow === true : false;
        return false;
    }

    // The folders after the apps. A press opens one in the file manager.
    readonly property var _places: {
        const places = [];
        if (Appearance.dockDownloads)
            places.push({
                "id": "place:downloads",
                "place": true,
                "name": qsTr("Downloads"),
                "desktopIcon": "folder-download",
                "iconName": "download",
                "url": StandardPaths.writableLocation(StandardPaths.DownloadLocation)
            });
        if (Appearance.dockTrash)
            places.push({
                "id": "place:trash",
                "place": true,
                "name": qsTr("Trash"),
                "desktopIcon": "user-trash",
                "iconName": "trash",
                "url": "trash:///"
            });
        return places;
    }
    readonly property var _entries: {
        const apps = appsModel ? Array.from(appsModel.items || []) : [];
        const line = panel._places.length > 0 && apps.length > 0 && apps[apps.length - 1].separator !== true;
        return apps.concat(line ? [
            {
                "separator": true
            }
        ] : [], panel._places);
    }

    // Opens a place in the program of the user for its address. The default can
    // hold the thread of the interface while the desktop portal starts, so a
    // shell gives its own function.
    property var openLocation: location => Qt.openUrlExternally(location)

    // Opens the place with this id. An app is no place.
    function _openPlace(id: string): bool {
        const place = panel._places.find(entry => entry.id === id);
        if (!place)
            return false;
        panel.closePanel();
        panel.openLocation(place.url);
        return true;
    }
    readonly property int _openIndex: {
        void _entries;
        if (!openAppId)
            return -1;
        if (appsModel && typeof appsModel.indexOfApp === "function")
            return appsModel.indexOfApp(openAppId);
        for (let i = 0; i < _entries.length; ++i) {
            const entry = _entries[i];
            if (entry && entry.separator !== true && String(entry.id || "") === openAppId)
                return i;
        }
        return -1;
    }
    readonly property var _openApp: {
        void panel._entries;
        if (!panel.openAppId)
            return null;
        if (panel.appsModel) {
            const found = panel.appsModel.appById(panel.openAppId);
            if (found && found.id)
                return found;
        }
        if (panel._openIndex >= 0 && panel._openIndex < panel._entries.length)
            return panel._entries[panel._openIndex];
        return null;
    }

    function closePanel(): void {
        panel.openAppId = "";
        panel.moreOpen = false;
    }

    onLockedChanged: {
        if (locked && panel._panelOpen)
            panel.closePanel();
    }

    on_EntriesChanged: {
        if (panel.openAppId !== "" && panel._openIndex < 0)
            panel.openAppId = "";
        if (panel.moreOpen && dock.strip.hidden.length === 0)
            panel.moreOpen = false;
    }

    edge: _dockEdge === "top" ? PanelWindow.Top : _dockEdge === "left" ? PanelWindow.Left : _dockEdge === "right" ? PanelWindow.Right : PanelWindow.Bottom
    panelLayer: PanelWindow.LayerTop
    exclusiveZoneEnabled: Appearance.dockAutoHide === "never"
    thickness: _dockThickness
    shadowSize: Math.max(480, (panel.screen ? (panel._vertical ? panel.screen.geometry.width : panel.screen.geometry.height) : 1080) - panel._dockThickness)
    focus: true
    keyboardFocus: panel._panelOpen ? PanelWindow.Exclusive : PanelWindow.None

    // Click-through everywhere outside the centered dock pill at rest. Uses a
    // thin aligned edge reveal strip when hidden, and the full surface when a
    // dock panel is open so outside clicks dismiss cleanly.
    inputRegion: {
        if (panel._panelOpen)
            return [Qt.rect(0, 0, panel.width, panel.height)];
        if (panel._entries.length === 0)
            return [];
        const screenSpan = panel._vertical ? panel.height : panel.width;
        const extraAlong = Math.round(panel._iconSize * Math.max(0, Appearance.dockMagnify - 1) * 2) + 2 * Design.Metrics.space8;
        const pillSpan = Math.min(screenSpan, Math.max(panel._dockThickness, Math.ceil(dock.strip.extent + 2 * Design.Metrics.space8 + extraAlong)));
        const offset = Math.max(0, Math.floor((screenSpan - pillSpan) / 2));
        if (panel._shouldHide) {
            if (panel._dockEdge === "top")
                return [Qt.rect(offset, 0, pillSpan, 4)];
            if (panel._dockEdge === "left")
                return [Qt.rect(0, offset, 4, pillSpan)];
            if (panel._dockEdge === "right")
                return [Qt.rect(Math.max(0, panel.width - 4), offset, 4, pillSpan)];
            return [Qt.rect(offset, Math.max(0, panel.height - 4), pillSpan, 4)];
        }
        const extraDepth = Math.round(panel._iconSize * Math.max(0, Appearance.dockMagnify - 1)) + Design.Metrics.space12;
        const band = panel._dockThickness + extraDepth;
        if (panel._dockEdge === "top")
            return [Qt.rect(offset, 0, pillSpan, band)];
        if (panel._dockEdge === "left")
            return [Qt.rect(0, offset, band, pillSpan)];
        if (panel._dockEdge === "right")
            return [Qt.rect(Math.max(0, panel.width - band), offset, band, pillSpan)];
        return [Qt.rect(offset, Math.max(0, panel.height - band), pillSpan, band)];
    }

    Keys.onEscapePressed: event => {
        if (panel._panelOpen) {
            panel.closePanel();
            event.accepted = true;
        }
    }

    Connections {
        target: panel.Window.window
        function onActiveChanged(): void {
            if (!panel.Window.window || !panel._panelOpen)
                return;
            if (panel.Window.window.active)
                Qt.callLater(() => panel.forceActiveFocus());
            else
                panel.closePanel();
        }
    }

    Connections {
        target: typeof Popouts !== "undefined" ? Popouts : null
        function onModalActiveChanged(): void {
            if (Popouts.modalActive && panel._panelOpen)
                panel.closePanel();
        }
    }

    Connections {
        target: dock.strip
        function onHiddenChanged(): void {
            if (panel.moreOpen && dock.strip.hidden.length === 0)
                panel.moreOpen = false;
        }
    }

    on_PanelOpenChanged: {
        if (panel._panelOpen)
            Qt.callLater(() => panel.forceActiveFocus());
    }

    Item {
        id: backdrop

        anchors.fill: parent
        visible: panel._panelOpen

        TapHandler {
            enabled: panel._panelOpen
            onTapped: panel.closePanel()
        }
    }

    HoverHandler {
        id: dockHover
        enabled: Appearance.dockAutoHide !== "never"
    }

    Component {
        id: appIconComponent

        AppStripIcon {}
    }

    Design.Dock {
        id: dock

        anchors.fill: parent
        model: panel._entries
        edge: panel._dockEdge
        iconSize: panel._iconSize
        magnify: Appearance.dockMagnify
        art: appIconComponent
        names: Appearance.appsNames
        indicators: Appearance.appsIndicators
        focusPill: Appearance.appsFocusPill
        badges: Appearance.appsBadges
        counts: Appearance.appsCounts
        lively: Appearance.appsLively
        lines: Appearance.appsLines
        hidden: panel._shouldHide
        open: panel._openIndex
        moreOpen: panel.moreOpen
        contentWidth: Math.min(panel._usableWidth, panel.moreOpen ? overflowPanel.implicitWidth : windowsPanel.implicitWidth)
        contentHeight: Math.min(panel._usableHeight, panel.moreOpen ? overflowPanel.implicitHeight : windowsPanel.implicitHeight)

        onActivated: index => {
            const entry = panel._entries[index];
            if (!entry || entry.separator === true)
                return;
            const id = String(entry.id || "");
            if (!id || panel._openPlace(id) || !panel.appsModel)
                return;
            if (!entry.running) {
                panel.closePanel();
                panel.appsModel.launchApp(id);
                return;
            }
            if ((entry.windows ?? 0) === 1 && entry.windowId) {
                panel.closePanel();
                panel.appsModel.focusWindow(String(entry.windowId));
                return;
            }
            if ((entry.windows ?? 0) === 1) {
                panel.closePanel();
                panel.appsModel.focusApp(id);
                return;
            }
            if (panel.openAppId === id) {
                panel.closePanel();
                return;
            }
            panel.moreOpen = false;
            panel.openAppId = id;
        }

        onMenuRequested: index => {
            const entry = panel._entries[index];
            // A place has no windows and no menu.
            if (!entry || entry.separator === true || entry.place === true)
                return;
            const id = String(entry.id || "");
            if (!id)
                return;
            if (panel.openAppId === id) {
                panel.closePanel();
                return;
            }
            panel.moreOpen = false;
            panel.openAppId = id;
        }

        onMoreRequested: {
            if (panel.moreOpen) {
                panel.closePanel();
                return;
            }
            panel.openAppId = "";
            panel.moreOpen = true;
        }

        // Absorb pointer presses inside the open dock panel so the dismiss
        // backdrop never closes it when clicking labels or padding.
        MouseArea {
            anchors.fill: parent
            z: -1
            enabled: panel._panelOpen
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        }

        AppWindowsPanel {
            id: windowsPanel

            visible: !panel.moreOpen && panel._openApp !== null
            inDrawer: true
            app: panel._openApp
            onWindowActivated: windowId => {
                if (panel.appsModel)
                    panel.appsModel.focusWindow(windowId);
            }
            onWindowClosed: windowId => {
                if (panel.appsModel)
                    panel.appsModel.closeWindow(windowId);
            }
            onNewWindowRequested: appId => {
                if (panel.appsModel)
                    panel.appsModel.launchApp(appId);
            }
            onTogglePinRequested: appId => {
                if (panel.appsModel)
                    panel.appsModel.togglePinned(appId);
            }
            onQuitRequested: appId => {
                if (panel.appsModel)
                    panel.appsModel.quitApp(appId);
            }
            onCloseRequested: panel.closePanel()
        }

        AppOverflowPanel {
            id: overflowPanel

            visible: panel.moreOpen
            inDrawer: true
            hiddenApps: dock.strip.hidden
            onAppActivated: (appId, windowId) => {
                if (panel._openPlace(appId) || !panel.appsModel)
                    return;
                if (windowId !== "") {
                    panel.closePanel();
                    panel.appsModel.focusWindow(windowId);
                    return;
                }
                const entry = panel.appsModel.appById(appId);
                if (!entry || !entry.id || !entry.running) {
                    panel.closePanel();
                    panel.appsModel.launchApp(appId);
                } else if ((entry.windows ?? 0) === 1) {
                    panel.closePanel();
                    panel.appsModel.focusApp(appId);
                } else {
                    panel.moreOpen = false;
                    panel.openAppId = String(entry.id);
                }
            }
            onAppMenuRequested: appId => {
                if (panel._places.some(place => place.id === appId))
                    return;
                panel.moreOpen = false;
                panel.openAppId = appId;
            }
            onCloseRequested: panel.closePanel()
        }
    }
}
