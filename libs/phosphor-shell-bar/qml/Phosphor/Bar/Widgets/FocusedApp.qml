// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Shell

Item {
    id: root

    property real railT: 0.15
    property bool narrow: false
    property string screenName: ""

    readonly property string _resolvedScreen: screenName !== "" ? screenName : (Screen.name || "")
    readonly property var placementMap: _resolvedScreen !== "" ? PlacementMap.forScreen(_resolvedScreen) : null
    readonly property var activeWindow: Toplevels.activeToplevel || (placementMap ? placementMap.windows.find(w => w.focused) : null)
    readonly property string appId: activeWindow && activeWindow.appId ? String(activeWindow.appId).split(".").pop() : ""
    readonly property string appName: appId ? appId.charAt(0).toUpperCase() + appId.slice(1) : ""
    readonly property bool shown: appName !== ""
    readonly property string _iconName: {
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
    implicitHeight: shown ? Design.Metrics.barHeight - Design.Metrics.space12 : 0

    Accessible.role: Accessible.Indicator
    Accessible.name: root.appName

    Row {
        id: row

        anchors.centerIn: parent
        width: Math.min(implicitWidth, Math.max(0, root.width - 2 * Design.Metrics.space10))
        spacing: Design.Metrics.iconGap

        Design.Icon {
            id: glyph

            anchors.verticalCenter: parent.verticalCenter
            name: root._iconName
            color: Design.Theme.text
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: !root.narrow && root.appName !== ""
            width: Math.min(implicitWidth, Math.max(0, 200 - 2 * Design.Metrics.space10 - glyph.width - Design.Metrics.iconGap))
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
