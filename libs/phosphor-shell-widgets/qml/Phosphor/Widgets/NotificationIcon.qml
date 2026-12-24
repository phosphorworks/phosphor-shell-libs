// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// The icon of the sender in the tile of a notification. Every icon looks as large as the icons of
// Phosphor.Design there.
//
//   NotificationIcon { source: notification.appIcon; color: tone }
Item {
    id: root
    // An icon name of freedesktop, a file or a URL.
    property string source
    property color color: Design.Theme.accent
    // The icon of Phosphor.Design for a sender with no icon, or with one that the theme does not have.
    property string fallback: "bell"
    // The icon of Phosphor.Design that shows. It is empty while the icon of the sender shows.
    readonly property string glyph: _known || (source === "" || senderIcon.useFallbackVector ? fallback : "")
    readonly property string _known: _names[source.endsWith("-symbolic") ? source.slice(0, -9) : source] ?? ""
    readonly property var _names: ({
            "applications-multimedia": "music",
            "audio-headphones": "headphones",
            "audio-headset": "headphones",
            "audio-input-microphone": "microphone",
            "audio-x-generic": "music",
            "battery": "battery",
            "battery-low": "battery",
            "bluetooth": "bluetooth",
            "camera-photo": "camera",
            "camera-video": "camera",
            "checkmark": "check",
            "computer": "screen",
            "cpu": "chip",
            "dialog-error": "error",
            "dialog-information": "info",
            "dialog-ok": "check",
            "dialog-ok-apply": "check",
            "dialog-password": "key",
            "dialog-question": "help",
            "dialog-warning": "warning",
            "document-save": "save",
            "drive-harddisk": "disk",
            "folder": "folder",
            "folder-pictures": "image",
            "image-x-generic": "image",
            "input-gaming": "game",
            "input-keyboard": "keyboard",
            "input-mouse": "mouse",
            "internet-chat": "chat",
            "internet-web-browser": "globe",
            "memory": "memory",
            "network-bluetooth": "bluetooth",
            "network-wired": "network",
            "network-wireless": "wifi",
            "notifications": "bell",
            "object-locked": "lock",
            "phone": "phone",
            "preferences-system-bluetooth": "bluetooth",
            "security-high": "shield",
            "security-low": "shield",
            "security-medium": "shield",
            "starred": "star",
            "system-software-update": "download",
            "user-trash": "trash",
            "utilities-system-monitor": "activity",
            "utilities-terminal": "terminal",
            "video-card": "gpu",
            "video-display": "screen",
            "view-calendar": "calendar"
        })
    implicitWidth: Design.Metrics.iconSize
    implicitHeight: Design.Metrics.iconSize
    Design.Icon {
        anchors.centerIn: parent
        name: root.glyph
        color: root.color
    }
    ShellIcon {
        id: senderIcon
        objectName: "senderIcon"
        anchors.centerIn: parent
        // The picture of an app fills its box, and a drawing has a margin in it.
        width: drawing !== "" ? Design.Metrics.iconSize : Design.Metrics.iconSmall
        height: width
        source: root._known ? "" : root.source
        isMask: false
        color: root.color
        // Not `visible`: the icon theme can still find the icon later.
        opacity: root.glyph === "" ? 1 : 0
        fallback: "notifications"
    }
}
