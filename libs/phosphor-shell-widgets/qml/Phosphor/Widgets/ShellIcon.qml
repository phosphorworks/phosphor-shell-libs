// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import org.kde.kirigami as Kirigami
import Phosphor.Theme

Item {
    id: root
    property string source: ""
    property color color: Appearance.text
    property bool isMask: true
    property string fallback: "application-x-executable"
    implicitWidth: 19
    implicitHeight: 19
    // QColor can stringify HSL-derived values as an SVG-incompatible extended
    // hex color. Encode ordinary sRGB channels explicitly for the SVG renderer.
    readonly property string strokeColor: "#" + [color.r, color.g, color.b].map(channel => ("0" + Math.round(channel * 255).toString(16)).slice(-2)).join("")
    // Normalize freedesktop `-symbolic` variants so callers using either form
    // resolve to the same crisp inline vector without relying on a platform icon theme.
    function vectorPath(rawKey: string): string {
        const iconKey = rawKey.endsWith("-symbolic") ? rawKey.slice(0, -9) : rawKey;
        if (iconKey === "security-high")
            return '<path d="M12 2 L20 6 V12 Q20 18 12 22 Q4 18 4 12 V6 Z M12 7 V13 M12 17 V17.1"/>';
        if (iconKey === "dialog-warning")
            return '<path d="M12 3 L21 20 H3 Z M12 9 V14 M12 17 V17.1"/>';
        if (iconKey === "view-visible")
            return '<path d="M2 12 Q12 -1 22 12 Q12 25 2 12 Z"/><circle cx="12" cy="12" r="3"/>';
        if (iconKey === "dialog-ok-apply" || iconKey === "checkmark")
            return '<path d="M5 12 L10 17 L20 6"/>';
        if (iconKey === "go-down" || iconKey === "go-up")
            return iconKey === "go-down" ? '<path d="M6 9 L12 15 L18 9"/>' : '<path d="M6 15 L12 9 L18 15"/>';
        if (iconKey === "phosphor-tray")
            return '<path d="M3 14 H8 L10 17 H14 L16 14 H21 V21 H3 Z M5 10 V4 H19 V10 M9 7 H15"/>';
        if (iconKey === "cpu")
            return '<rect x="5" y="5" width="14" height="14" rx="3"/><rect x="9" y="9" width="6" height="6" rx="1"/><path d="M9 2 V5 M15 2 V5 M9 19 V22 M15 19 V22 M2 9 H5 M2 15 H5 M19 9 H22 M19 15 H22"/>';
        if (iconKey === "video-card")
            return '<rect x="3" y="5" width="18" height="13" rx="2"/><circle cx="11" cy="11.5" r="3.5"/><path d="M2 3 V20 M7 18 V21 H16 V18 M17 8 H18 M17 12 H18"/>';
        if (iconKey === "memory")
            return '<rect x="2" y="5" width="20" height="12" rx="1"/><path d="M6 8 V13 M10 8 V13 M14 8 V13 M18 8 V13 M5 17 V20 M9 17 V20 M13 17 V20 M17 17 V20 M21 17 V20"/>';
        if (iconKey === "network-transfer")
            return '<path d="M7 3 V21 M3 7 L7 3 L11 7 M17 3 V21 M13 17 L17 21 L21 17"/>';
        if (iconKey === "drive-harddisk")
            return '<path d="M6 3 H18 L22 14 V21 H2 V14 Z M2 14 H22 M17 18 H18"/>';
        if (iconKey === "preferences-system" || iconKey === "configure" || iconKey === "applications-system")
            return '<path d="M3 7 H21 M3 17 H21"/><circle cx="8" cy="7" r="3" fill="none"/><circle cx="16" cy="17" r="3" fill="none"/>';
        if (iconKey === "color-palette")
            return '<path d="M12 3 C7 3 3 7 3 12 C3 17 7 21 12 21 C14.3 21 15.5 19.8 15.5 18.3 C15.5 17.3 14.8 16.6 14.8 15.9 C14.8 15.1 15.5 14.5 16.4 14.5 H18 C19.8 14.5 21 13.3 21 11.5 C21 6.7 17.2 3 12 3 Z"/><circle cx="8" cy="10" r="1"/><circle cx="12" cy="7" r="1"/><circle cx="16" cy="9" r="1"/><circle cx="9" cy="15" r="1"/>';
        if (iconKey === "utilities-system-monitor")
            return '<rect x="2" y="3" width="20" height="14" rx="2"/><path d="M8 21 H16 M12 17 V21 M5 12 L8 9 L11 13 L15 7 L19 10"/>';
        if (iconKey === "preferences-desktop-wallpaper" || iconKey === "image-x-generic" || iconKey === "folder-pictures")
            return '<rect x="3" y="3" width="18" height="18" rx="3"/><circle cx="8" cy="8" r="1.5"/><path d="M3 17 L8 12 L12 16 L16 10 L21 17"/>';
        if (iconKey === "view-split-left-right")
            return '<rect x="3" y="3" width="8" height="18" rx="2"/><rect x="15" y="3" width="6" height="7" rx="1.5"/><rect x="15" y="14" width="6" height="7" rx="1.5"/>';
        if (iconKey === "view-grid" || iconKey === "applications-all")
            return '<rect x="3" y="3" width="7" height="7" rx="1.5"/><rect x="14" y="3" width="7" height="7" rx="1.5"/><rect x="3" y="14" width="7" height="7" rx="1.5"/><rect x="14" y="14" width="7" height="7" rx="1.5"/>';
        if (iconKey === "view-more")
            return '<circle cx="6" cy="12" r="1.2"/><circle cx="12" cy="12" r="1.2"/><circle cx="18" cy="12" r="1.2"/>';
        if (iconKey === "view-refresh" || iconKey === "system-reboot")
            return '<path d="M20 12 A8 8 0 1 1 17.5 6.2 M18 3 V7 H14"/>';
        if (iconKey === "object-locked" || iconKey === "object-unlocked")
            return '<rect x="5" y="10" width="14" height="11" rx="2"/><path d="M9 10 V6 A3 3 0 0 1 15 6' + (iconKey === "object-locked" ? ' V10' : '') + ' M12 14 V17"/>';
        if (iconKey === "input-keyboard")
            return '<rect x="2" y="5" width="20" height="14" rx="3"/><path d="M5 9 H6 M9 9 H10 M13 9 H14 M17 9 H18 M5 12 H6 M9 12 H10 M13 12 H14 M17 12 H18 M7 15 H17"/>';
        if (iconKey === "input-mouse")
            return '<rect x="6" y="3" width="12" height="18" rx="6"/><path d="M12 3 V10 M6 10 H18"/>';
        if (iconKey === "input-gaming")
            return '<path d="M6 8 H18 A4 4 0 0 1 22 12 L21 17 A3 3 0 0 1 16 18 L14 15 H10 L8 18 A3 3 0 0 1 3 17 L2 12 A4 4 0 0 1 6 8 Z M7 11 V14 M5.5 12.5 H8.5"/><circle cx="16.5" cy="11.5" r="0.6"/><circle cx="18" cy="13" r="0.6"/>';
        if (iconKey === "input-tablet")
            return '<rect x="3" y="5" width="18" height="14" rx="2"/><path d="M14 9 L19 4"/>';
        if (iconKey === "phone")
            return '<rect x="7" y="2" width="10" height="20" rx="2"/><path d="M11 18 H13"/>';
        if (iconKey === "computer" || iconKey === "video-display")
            return '<rect x="3" y="4" width="18" height="12" rx="2"/><path d="M8 20 H16 M12 16 V20"/>';
        if (iconKey === "camera-video" || iconKey === "camera-photo")
            return '<path d="M3 8 H7 L9 5 H15 L17 8 H21 V19 H3 Z"/><circle cx="12" cy="13.5" r="3"/>';
        if (iconKey === "printer")
            return '<path d="M6 9 V4 H18 V9 M6 17 H4 V10 H20 V17 H18 M6 14 H18 V20 H6 Z"/>';
        if (iconKey === "notifications")
            return '<path d="M4 17 H20 L18 14 V9 A6 6 0 0 0 6 9 V14 Z M10 21 H14"/>';
        if (iconKey === "notifications-disabled")
            return '<path d="M4 17 H20 L18 14 V9 A6 6 0 0 0 6 9 V14 Z M10 21 H14 M4 4 L20 20"/>';
        if (iconKey === "system-shutdown")
            return '<path d="M12 2 V12 M6 5 A9 9 0 1 0 18 5"/>';
        if (iconKey === "system-log-out")
            return '<path d="M10 4 H5 V20 H10 M14 8 L19 12 L14 16 M9 12 H19"/>';
        if (iconKey === "arrow-right")
            return '<path d="M4 12 H20 M14 6 L20 12 L14 18"/>';
        if (iconKey === "arrow-left")
            return '<path d="M20 12 H4 M10 6 L4 12 L10 18"/>';
        if (iconKey === "arrow-down")
            return '<path d="M12 4 V20 M6 14 L12 20 L18 14"/>';
        if (iconKey === "arrow-up")
            return '<path d="M12 20 V4 M6 10 L12 4 L18 10"/>';
        if (iconKey === "media-skip-backward")
            return '<path d="M17 6 L8 12 L17 18 Z M5 5 V19"/>';
        if (iconKey === "media-skip-forward")
            return '<path d="M7 6 L16 12 L7 18 Z M19 5 V19"/>';
        if (iconKey === "network-wired")
            return '<rect x="9" y="3" width="6" height="5" rx="1"/><rect x="3" y="16" width="6" height="5" rx="1"/><rect x="15" y="16" width="6" height="5" rx="1"/><path d="M12 8 V12 M6 16 V12 H18 V16"/>';
        if (iconKey === "network-offline")
            return '<path d="M3 8 Q12 1 21 8 M6 12 Q12 7 18 12 M9 16 Q12 13 15 16 M4 4 L20 20"/>';
        if (iconKey === "network-connect")
            return '<path d="M10 14 L14 10 M8 11 L5 14 A3.5 3.5 0 0 0 10 19 L13 16 M16 13 L19 10 A3.5 3.5 0 0 0 14 5 L11 8"/>';
        if (iconKey.indexOf("network-mobile") === 0 || iconKey === "network-modem" || iconKey === "modem")
            return '<path d="M4 19 V16 M9 19 V13 M14 19 V9 M19 19 V5"/>';
        if (iconKey.indexOf("network-wireless") === 0)
            return '<path d="M3 8 Q12 1 21 8 M6 12 Q12 7 18 12 M9 16 Q12 13 15 16"/><circle cx="12" cy="20" r="0.7"/>' + (iconKey.indexOf("disconnected") >= 0 || iconKey.indexOf("offline") >= 0 ? '<path d="M4 4 L20 20"/>' : '');
        if (iconKey.indexOf("bluetooth") === 0 || iconKey.indexOf("network-bluetooth") === 0 || iconKey === "preferences-system-bluetooth")
            return '<path d="M7 7 L17 17 L12 21 L12 3 L17 7 L7 17"/>' + (iconKey.indexOf("inactive") >= 0 || iconKey.indexOf("disabled") >= 0 ? '<path d="M4 4 L20 20"/>' : '');
        if (iconKey === "flightmode-on" || iconKey === "airplane-mode")
            return '<path d="M12 2 L14 9 L21 12 V14 L14 13 L14 18 L17 20 V22 L12 20.5 L7 22 V20 L10 18 L10 13 L3 14 V12 L10 9 Z"/>';
        if (iconKey === "speedometer")
            return '<path d="M4 17 A9 9 0 1 1 20 17 M12 14 L16 9"/><circle cx="12" cy="14" r="1.5"/>';
        if (iconKey === "power-profile-performance")
            return '<path d="M13 2 L4 14 H11 L10 22 L20 10 H13 Z"/>';
        if (iconKey === "preferences-system-power-management")
            return '<path d="M9 3 V8 M15 3 V8 M6 8 H18 V12 A6 6 0 0 1 6 12 Z M12 18 V22"/>';
        if (iconKey.indexOf("brightness") === 0 || iconKey === "preferences-desktop-theme" || iconKey === "weather-clear")
            return '<circle cx="12" cy="12" r="4"/><path d="M12 2 V4 M12 20 V22 M2 12 H4 M20 12 H22 M5 5 L6.5 6.5 M17.5 17.5 L19 19 M5 19 L6.5 17.5 M17.5 6.5 L19 5"/>';
        if (iconKey.indexOf("audio-volume") === 0)
            return '<path d="M4 9 H8 L13 5 V19 L8 15 H4 Z"/>' + (iconKey.indexOf("muted") >= 0 ? '<path d="M17 9 L22 15 M22 9 L17 15"/>' : '<path d="M17 8 Q21 12 17 16 M20 5 Q27 12 20 19"/>');
        if (iconKey === "audio-headphones" || iconKey === "audio-headset")
            return '<path d="M4 14 V12 A8 8 0 0 1 20 12 V14"/><rect x="3" y="13" width="4" height="7" rx="1.5"/><rect x="17" y="13" width="4" height="7" rx="1.5"/>';
        if (iconKey === "audio-speakers" || iconKey === "audio-card")
            return '<rect x="5" y="3" width="14" height="18" rx="2"/><circle cx="12" cy="8" r="1.5"/><circle cx="12" cy="15" r="3"/>';
        if (iconKey === "audio-input-microphone" || iconKey.indexOf("microphone-sensitivity") === 0)
            return '<rect x="9" y="3" width="6" height="11" rx="3"/><path d="M6 11 A6 6 0 0 0 18 11 M12 17 V21 M9 21 H15"/>' + (iconKey.indexOf("muted") >= 0 ? '<path d="M4 4 L20 20"/>' : '');
        if (iconKey === "weather-clear-night" || iconKey === "system-suspend")
            return '<path d="M20 15 A9 9 0 0 1 9 4 A9 9 0 1 0 20 15 Z"/>';
        if (iconKey === "appointment-new" || iconKey === "view-calendar")
            return '<rect x="3" y="5" width="18" height="16" rx="2"/><path d="M3 10 H21 M8 3 V6 M16 3 V6"/>';
        if (iconKey.indexOf("battery") === 0)
            return '<rect x="2" y="6" width="18" height="12" rx="3"/><path d="M23 10 V14 M6 9 V15 M10 9 V15 M14 9 V15"/>';
        if (iconKey === "media-playback-pause")
            return '<path d="M9 7 V17 M15 7 V17"/>';
        if (iconKey === "media-playback-start")
            return '<path d="M8 5 L19 12 L8 19 Z"/>';
        if (iconKey === "media-optical")
            return '<circle cx="12" cy="12" r="9"/><circle cx="12" cy="12" r="3"/>';
        if (iconKey.indexOf("go-next") === 0)
            return '<path d="M9 5 L16 12 L9 19"/>';
        if (iconKey.indexOf("go-previous") === 0)
            return '<path d="M15 5 L8 12 L15 19"/>';
        if (iconKey === "window-close")
            return '<path d="M7 7 L17 17 M17 7 L7 17"/>';
        if (iconKey === "audio-x-generic" || iconKey === "applications-multimedia")
            return '<path d="M9 18 V5 L20 3 V16 M9 8 L20 6"/><ellipse cx="6" cy="18" rx="3" ry="3"/><ellipse cx="17" cy="16" rx="3" ry="3"/>';
        if (iconKey === "system-search" || iconKey === "edit-find")
            return '<circle cx="10" cy="10" r="7"/><path d="M15 15 L21 21"/>';
        if (iconKey === "edit-clear")
            return '<path d="M9 6 H20 V18 H9 L3 12 Z M12 9.5 L17 14.5 M17 9.5 L12 14.5"/>';
        if (iconKey === "edit-delete")
            return '<path d="M4 7 H20 M9 7 V4 H15 V7 M6 7 L7 20 H17 L18 7 M10 11 V16 M14 11 V16"/>';
        if (iconKey === "edit-paste")
            return '<rect x="5" y="5" width="14" height="17" rx="2"/><path d="M9 5 V3 H15 V5 M9 11 H15 M9 15 H15"/>';
        if (iconKey === "list-add")
            return '<path d="M12 5 V19 M5 12 H19"/>';
        if (iconKey === "pin")
            return '<path d="M9 4 H15 L14 10 L17 13 V15 H7 V13 L10 10 Z M12 15 V21"/>';
        if (iconKey === "document-save")
            return '<path d="M4 3 H16 L20 7 V20 H4 Z M8 3 V9 H15 V3 M8 20 V14 H16 V20"/>';
        if (iconKey === "document-export")
            return '<path d="M12 3 V14 M8 7 L12 3 L16 7 M5 13 V20 H19 V13"/>';
        if (iconKey === "document-import")
            return '<path d="M12 14 V3 M8 10 L12 14 L16 10 M5 13 V20 H19 V13"/>';
        if (iconKey === "accessories-calculator")
            return '<rect x="4" y="2" width="16" height="20" rx="2"/><rect x="7" y="5" width="10" height="4" rx="1"/><path d="M8 13 H9 M12 13 H13 M16 13 H17 M8 17 H9 M12 17 H13 M16 17 H17"/>';
        if (iconKey === "preferences-system-windows")
            return '<rect x="3" y="4" width="18" height="16" rx="2"/><path d="M3 9 H21 M7 6.5 H7.1 M10 6.5 H10.1"/>';
        if (iconKey === "application-x-executable")
            return '<path d="M12 3 L20 7.5 V16.5 L12 21 L4 16.5 V7.5 Z M12 12 L20 7.5 M12 12 L4 7.5 M12 12 V21"/>';
        if (iconKey === "utilities-terminal")
            return '<rect x="2" y="3" width="20" height="18" rx="4"/><path d="M6 8 L10 12 L6 16 M14 16 H18"/>';
        if (iconKey === "internet-web-browser")
            return '<circle cx="12" cy="12" r="9"/><ellipse cx="12" cy="12" rx="4" ry="9"/><path d="M3 12 H21"/>';
        if (iconKey === "folder")
            return '<path d="M3 6 H10 L12 9 H21 V20 H3 Z M3 6 V4 H10 L12 6 H20 V9"/>';
        return "";
    }
    readonly property string drawing: vectorPath(source)
    readonly property string fallbackDrawing: vectorPath(fallback)
    readonly property bool useFallbackVector: root.source !== "" && root.drawing === "" && themeIcon.status !== Kirigami.Icon.Ready && root.fallbackDrawing !== ""
    readonly property string activeDrawing: root.drawing !== "" ? root.drawing : (root.useFallbackVector ? root.fallbackDrawing : "")
    Image {
        anchors.fill: parent
        visible: root.activeDrawing !== ""
        sourceSize.width: width * Screen.devicePixelRatio
        sourceSize.height: height * Screen.devicePixelRatio
        source: root.activeDrawing ? "data:image/svg+xml," + encodeURIComponent('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><g fill="none" stroke="' + root.strokeColor + '" stroke-opacity="' + root.color.a + '" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round">' + root.activeDrawing + '</g></svg>') : ""
    }
    Kirigami.Icon {
        id: themeIcon
        anchors.fill: parent
        visible: root.drawing === "" && root.source !== ""
        opacity: root.useFallbackVector ? 0 : 1
        source: root.drawing === "" ? root.source : ""
        color: root.color
        isMask: root.isMask
        fallback: root.fallbackDrawing !== "" ? "" : root.fallback
    }
}
