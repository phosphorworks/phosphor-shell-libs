// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme

// Bar widget hosting Design.AppStrip over the shared pinned-and-running apps
// model. Launches unlaunched pinned apps, focuses single-window apps, and
// opens AppWindowsPanel / AppOverflowPanel in BarHost's unified drawer.
Item {
    id: root

    property real railT: 0.25
    property bool narrow: false
    property QtObject appsModel: typeof AppRegistry !== "undefined" ? AppRegistry : null
    property real maxWidth: narrow ? 150 : 360
    property real maximumWidth: 10000
    // One app and the button of the others.
    readonly property real minimumWidth: _hasApps ? Math.min(strip.implicitWidth, 2 * Design.Metrics.barHeight) : 0
    property string openAppId: ""
    property bool moreOpen: false

    // Populated before emitting activated() so shell.qml and BarHost know
    // which panel to open and which app icon to anchor the drawer to.
    property string requestedAction: ""
    property string requestedAppId: ""
    property Item _pendingAnchor: null
    readonly property Item requestAnchor: moreOpen ? strip.moreItem : (_openIndex >= 0 ? strip.itemAt(_openIndex) : _pendingAnchor)
    readonly property var hiddenApps: strip.hidden

    signal activated

    onOpenAppIdChanged: {
        if (openAppId === "" && !moreOpen)
            _pendingAnchor = null;
    }
    onMoreOpenChanged: {
        if (!moreOpen && openAppId === "")
            _pendingAnchor = null;
    }

    readonly property var _entries: appsModel ? (appsModel.items || []) : []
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

    readonly property bool _hasApps: _entries.length > 0
    visible: _hasApps
    implicitWidth: _hasApps ? Math.max(minimumWidth, Math.min(maxWidth, maximumWidth, strip.implicitWidth)) : 0
    implicitHeight: _hasApps ? strip.implicitHeight : 0

    Component {
        id: appIconComponent

        AppStripIcon {}
    }

    Design.AppStrip {
        id: strip

        anchors.verticalCenter: parent.verticalCenter
        width: root.width > 0 ? root.width : root.implicitWidth
        height: implicitHeight
        model: root._entries
        iconSize: Appearance.compact ? 20 : 22
        edge: Appearance.bottom ? "bottom" : "top"
        art: appIconComponent
        names: Appearance.appsNames
        indicators: Appearance.appsIndicators
        focusPill: Appearance.appsFocusPill
        badges: Appearance.appsBadges
        counts: Appearance.appsCounts
        lively: Appearance.appsLively
        lines: Appearance.appsLines
        open: root._openIndex
        moreOpen: root.moreOpen

        onActivated: index => {
            const entry = root._entries[index];
            if (!entry || entry.separator === true || !root.appsModel)
                return;
            const id = String(entry.id || "");
            if (!id)
                return;
            if (!entry.running) {
                root.appsModel.launchApp(id);
                return;
            }
            if ((entry.windows ?? 0) === 1 && entry.windowId) {
                root.appsModel.focusWindow(String(entry.windowId));
                return;
            }
            if ((entry.windows ?? 0) === 1) {
                root.appsModel.focusApp(id);
                return;
            }
            root.requestedAction = "windows";
            root.requestedAppId = id;
            root._pendingAnchor = strip.itemAt(index);
            root.activated();
        }

        onMenuRequested: index => {
            const entry = root._entries[index];
            if (!entry || entry.separator === true)
                return;
            const id = String(entry.id || "");
            if (!id)
                return;
            root.requestedAction = "windows";
            root.requestedAppId = id;
            root._pendingAnchor = strip.itemAt(index);
            root.activated();
        }

        onMoreRequested: {
            root.requestedAction = "more";
            root.requestedAppId = "";
            root._pendingAnchor = strip.moreItem;
            root.activated();
        }
    }
}
