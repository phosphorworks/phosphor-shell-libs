// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma Singleton

import QtQuick

// The icons of Phosphor.Design for the names of freedesktop.
QtObject {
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

    // The icon of Phosphor.Design for @p name, also with "-symbolic" at its end. Empty for a name that has none.
    function ofDesign(name: string): string {
        const key = name.endsWith("-symbolic") ? name.slice(0, -9) : name;
        return Object.prototype.hasOwnProperty.call(_names, key) ? _names[key] : "";
    }
}
