// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Widgets

// Full-color freedesktop icon delegate for Design.AppStrip / Design.Dock.
// Keeps every icon's own colors (never tinted, never dimmed when unlaunched),
// falling back to a Design.Icon line icon when no theme icon resolves.
Item {
    id: root

    readonly property var app: parent ? parent.app : null
    readonly property string desktopIcon: app && app.desktopIcon ? String(app.desktopIcon) : ""
    readonly property string fallbackIcon: app && app.iconName ? String(app.iconName) : "window"
    readonly property bool focused: app ? app.focused === true : false
    readonly property bool running: app ? app.running === true : false

    ThemeIcon {
        id: themeIcon

        anchors.fill: parent
        visible: root.desktopIcon !== ""
        opacity: themeIcon.status === ThemeIcon.Ready ? 1 : 0
        source: root.desktopIcon
        fallback: ""
        color: Design.Theme.text
        isMask: false
        smooth: true
    }

    Design.Icon {
        anchors.centerIn: parent
        visible: root.desktopIcon === "" || themeIcon.status !== ThemeIcon.Ready
        name: root.fallbackIcon
        size: Math.max(14, Math.round(Math.min(root.width, root.height) * 0.82))
        color: root.focused ? Design.Theme.accent : root.running ? Design.Theme.text : Design.Theme.muted
    }
}
