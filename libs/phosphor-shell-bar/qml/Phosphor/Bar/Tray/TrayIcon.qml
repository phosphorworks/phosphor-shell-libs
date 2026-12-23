// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Theme
import Phosphor.Widgets

Item {
    id: root
    property var entry: ({})
    property bool indicator: true
    property color tint: Appearance.muted
    implicitWidth: 21
    implicitHeight: 21
    readonly property bool _attention: !!entry.attention && !!entry.attentionIconUrl
    // An icon that leaves its color to the desktop is a mask in each mode, or a white one is lost on a light bar.
    readonly property bool _symbolic: Appearance.settings.trayIcons === "symbolic"
    readonly property bool _isMask: _symbolic || !!(_attention ? entry.attentionIconIsMask : entry.iconIsMask)
    ThemeIcon {
        objectName: "trayIconPicture"
        anchors.fill: parent
        source: root._attention ? root.entry.attentionIconUrl : root.entry.iconUrl || "application-x-executable"
        fallback: "application-x-executable"
        isMask: root._isMask
        color: root.tint
    }
    ThemeIcon {
        objectName: "trayIconOverlay"
        visible: !!root.entry.overlayIconUrl
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: Math.max(9, root.width * 0.5)
        height: width
        source: root.entry.overlayIconUrl || ""
        // On an icon that is a mask, a second mask is not visible.
        isMask: root._symbolic || (!root._isMask && !!root.entry.overlayIconIsMask)
        color: root.tint
    }
    Rectangle {
        visible: root.indicator && !!root.entry.attention
        anchors.right: parent.right
        anchors.top: parent.top
        width: 6
        height: 6
        radius: 3
        color: Appearance.danger
        border.width: 1
        border.color: Appearance.surface
    }
    Accessible.ignored: true
}
