// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Shell
import Phosphor.Widgets

Item {
    id: root

    property real railT: 0.15
    property bool narrow: false
    property string screenName: ""
    property real maximumWidth: 10000
    // The icon alone. The name goes when there is no room for it.
    readonly property real minimumWidth: shown ? Design.Metrics.iconSize + 2 * Design.Metrics.space10 : 0
    property QtObject appsModel: typeof AppRegistry !== "undefined" ? AppRegistry : null

    readonly property string _resolvedScreen: screenName !== "" ? screenName : (Screen.name || "")
    readonly property var placementMap: _resolvedScreen !== "" ? PlacementMap.forScreen(_resolvedScreen) : null
    property var activeWindow: Toplevels.activeToplevel || (placementMap ? placementMap.windows.find(w => w.focused) : null)
    readonly property string rawAppId: activeWindow && activeWindow.appId ? String(activeWindow.appId).trim() : ""
    readonly property string appId: rawAppId !== "" ? rawAppId.split(".").pop() : ""
    readonly property var _appEntry: {
        if (!appsModel || rawAppId === "")
            return null;
        void appsModel.items;
        if (typeof appsModel.appById === "function") {
            const found = appsModel.appById(rawAppId);
            if (found && (found.id || found.desktopIcon || found.name))
                return found;
        }
        return null;
    }
    readonly property string appName: _appEntry && _appEntry.name ? String(_appEntry.name) : (appId ? appId.charAt(0).toUpperCase() + appId.slice(1) : "")
    readonly property bool shown: appName !== ""
    readonly property string _desktopIcon: {
        if (_appEntry && _appEntry.desktopIcon)
            return String(_appEntry.desktopIcon);
        if (rawAppId !== "" && rawAppId.indexOf("/") < 0 && rawAppId.indexOf("\\") < 0)
            return rawAppId;
        return "";
    }
    readonly property string _iconName: {
        if (_appEntry && _appEntry.iconName)
            return String(_appEntry.iconName);
        const lower = appId.toLowerCase();
        if (lower.indexOf("term") >= 0 || lower.indexOf("kitty") >= 0 || lower.indexOf("foot") >= 0 || lower.indexOf("konsole") >= 0)
            return "terminal";
        if (lower.indexOf("fox") >= 0 || lower.indexOf("chrom") >= 0 || lower.indexOf("browser") >= 0)
            return "globe";
        if (lower.indexOf("code") >= 0 || lower.indexOf("vim") >= 0 || lower.indexOf("edit") >= 0)
            return "edit";
        if (lower.indexOf("file") >= 0 || lower.indexOf("dolphin") >= 0)
            return "folder";
        return "window";
    }

    visible: shown
    implicitWidth: shown ? Math.min(200, row.implicitWidth + 2 * Design.Metrics.space10) : 0
    readonly property real _nameRoom: Math.min(200, maximumWidth) - minimumWidth - Design.Metrics.iconGap
    implicitHeight: shown ? Design.Metrics.barHeight - Design.Metrics.space12 : 0

    Accessible.role: Accessible.Indicator
    Accessible.name: root.appName

    Row {
        id: row

        anchors.centerIn: parent
        width: Math.min(implicitWidth, Math.max(0, root.width - 2 * Design.Metrics.space10))
        spacing: Design.Metrics.iconGap

        Item {
            id: glyph

            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            width: Design.Metrics.iconSize
            height: Design.Metrics.iconSize

            ThemeIcon {
                id: themeIcon

                objectName: "focusedAppThemeIcon"
                anchors.fill: parent
                visible: root._desktopIcon !== ""
                opacity: themeIcon.status === ThemeIcon.Ready ? 1 : 0
                source: root._desktopIcon
                fallback: ""
                color: Design.Theme.text
                isMask: false
                smooth: true
            }

            Design.Icon {
                id: fallbackGlyph

                objectName: "focusedAppFallbackIcon"
                anchors.centerIn: parent
                visible: root._desktopIcon === "" || themeIcon.status !== ThemeIcon.Ready
                name: root._iconName
                color: Design.Theme.text
            }
        }

        Text {
            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            objectName: "focusedAppName"
            // A name of less than three or four letters says nothing.
            visible: !root.narrow && root.appName !== "" && root._nameRoom >= Math.min(implicitWidth, 32)
            width: Math.min(implicitWidth, Math.max(0, root._nameRoom))
            text: root.appName
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: Design.Theme.text
            font.family: Design.Metrics.fontUi
            font.pixelSize: Design.Metrics.textBody
            font.weight: Design.Metrics.weightStrong
        }
    }
}
