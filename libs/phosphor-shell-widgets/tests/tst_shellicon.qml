// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Contract tests for ShellIcon inline SVG resolution without a platform icon theme.

import QtQuick
import QtTest
import Phosphor.Widgets

TestCase {
    id: testCase

    name: "ShellIcon"
    when: windowShown
    visible: true
    width: 120
    height: 120

    Component {
        id: iconComp

        ShellIcon {}
    }

    function test_allShellPanelIconsResolveInline() {
        const names = [
            // Window chrome, navigation, and actions
            "window-close", "window-close-symbolic", "go-previous", "go-previous-symbolic", "go-next", "go-next-symbolic", "go-up", "go-up-symbolic", "go-down", "go-down-symbolic", "arrow-right", "arrow-left", "arrow-down", "arrow-up", "view-more-symbolic", "view-refresh", "view-grid", "view-split-left-right", "view-visible", "view-calendar", "appointment-new", "system-search", "edit-find", "edit-clear", "edit-delete", "edit-paste", "list-add", "pin", "document-save", "document-export", "document-import", "accessories-calculator", "preferences-system-windows", "applications-all", "application-x-executable", "checkmark", "dialog-ok-apply", "dialog-warning", "dialog-warning-symbolic", "security-high",
            // Settings, theme, power, lock, and notifications
            "configure", "preferences-system", "applications-system", "preferences-desktop-theme", "preferences-desktop-wallpaper", "preferences-system-bluetooth", "preferences-system-power-management", "color-palette", "folder", "folder-pictures", "image-x-generic", "object-locked", "object-locked-symbolic", "object-unlocked", "notifications", "notifications-disabled", "system-shutdown", "system-reboot", "system-suspend", "system-log-out", "weather-clear", "weather-clear-night", "weather-clear-night-symbolic", "brightness-low", "brightness-medium", "brightness-high", "flightmode-on", "speedometer", "power-profile-performance",
            // Network, Bluetooth, and device classes
            "network-wireless", "network-wireless-signal-excellent", "network-wireless-signal-ok", "network-wireless-disconnected", "network-wireless-acquiring", "network-wired", "network-offline", "network-connect", "network-mobile", "network-modem", "bluetooth", "network-bluetooth", "network-bluetooth-activated", "network-bluetooth-inactive", "network-bluetooth-symbolic", "audio-headphones", "audio-headset", "audio-speakers", "audio-speakers-symbolic", "audio-card", "audio-input-microphone", "microphone-sensitivity-muted", "audio-volume-high", "audio-volume-medium", "audio-volume-low", "audio-volume-muted", "audio-x-generic", "applications-multimedia", "media-optical", "media-playback-start", "media-playback-pause", "media-skip-backward", "media-skip-forward", "input-keyboard", "input-mouse", "input-gaming", "input-tablet", "phone", "computer", "video-display", "camera-video", "camera-photo", "printer",
            // Stats, battery, tray, and launcher categories
            "cpu", "video-card", "memory", "network-transfer", "drive-harddisk", "utilities-system-monitor", "utilities-terminal", "internet-web-browser", "phosphor-tray", "battery", "battery-low", "battery-missing", "battery-good-symbolic", "battery-profile-powersave"];

        const icon = createTemporaryObject(iconComp, testCase, {
            "width": 24,
            "height": 24
        });
        verify(icon, "ShellIcon instantiates");

        for (let i = 0; i < names.length; ++i) {
            icon.source = names[i];
            verify(icon.drawing !== "", "ShellIcon has inline SVG drawing for " + names[i]);
            verify(icon.children.length >= 2, "ShellIcon has inline Image and fallback Icon");
            compare(icon.children[0].visible, true, "Inline SVG Image is visible for " + names[i]);
            tryCompare(icon.children[0], "status", Image.Ready, 1000, "Inline SVG Image loaded for " + names[i]);
            compare(icon.children[1].visible, false, "Fallback Icon is hidden for " + names[i]);
        }
    }

    function test_symbolicVariantsMatchCanonicalDrawings() {
        const pairs = [["window-close", "window-close-symbolic"], ["go-previous", "go-previous-symbolic"], ["go-next", "go-next-symbolic"], ["go-up", "go-up-symbolic"], ["go-down", "go-down-symbolic"], ["object-locked", "object-locked-symbolic"], ["dialog-warning", "dialog-warning-symbolic"], ["network-bluetooth", "network-bluetooth-symbolic"], ["weather-clear-night", "weather-clear-night-symbolic"], ["audio-speakers", "audio-speakers-symbolic"], ["preferences-system", "configure"], ["dialog-ok-apply", "checkmark"], ["system-search", "edit-find"]];

        const a = createTemporaryObject(iconComp, testCase);
        const b = createTemporaryObject(iconComp, testCase);
        verify(a && b);

        for (let i = 0; i < pairs.length; ++i) {
            a.source = pairs[i][0];
            b.source = pairs[i][1];
            verify(a.drawing !== "", "Canonical drawing non-empty for " + pairs[i][0]);
            compare(b.drawing, a.drawing, pairs[i][1] + " matches " + pairs[i][0]);
        }
    }

    function test_unknownAppIconFallsBack() {
        const icon = createTemporaryObject(iconComp, testCase, {
            "width": 24,
            "height": 24
        });
        verify(icon);
        waitForRendering(icon);

        // Empty source renders neither inline SVG nor theme fallback cube.
        compare(icon.source, "");
        compare(icon.drawing, "");
        compare(icon.useFallbackVector, false, "Empty source does not trigger fallback vector");
        compare(icon.activeDrawing, "");
        compare(icon.children[0].visible, false, "Inline SVG Image is hidden for empty source");
        compare(icon.children[1].visible, false, "Theme icon is hidden for empty source");

        // Unknown theme icon falls back to the built-in inline fallback vector while keeping ThemeIcon mounted.
        icon.source = "org.example.custom-app";
        waitForRendering(icon);
        compare(icon.drawing, "", "Unknown app icon leaves inline drawing empty");
        tryCompare(icon, "useFallbackVector", true, 1000, "Unknown app icon activates built-in fallback vector");
        compare(icon.activeDrawing, icon.fallbackDrawing);
        verify(icon.activeDrawing !== "");
        compare(icon.children[0].visible, true, "Inline fallback SVG Image is visible for unknown app icon");
        tryCompare(icon.children[0], "status", Image.Ready, 1000, "Inline fallback SVG loaded");
        compare(icon.children[1].visible, true, "Theme icon remains visible for future theme reloads");
        compare(icon.children[1].opacity, 0, "Unresolved theme icon is transparent behind fallback vector");
    }

    Component {
        id: themeIconComp

        ThemeIcon {}
    }

    Component {
        id: markComp

        PhosphorMark {}
    }

    function test_themeIconStatusAndPhosphorMark() {
        const ti = createTemporaryObject(themeIconComp, testCase, {
            "width": 24,
            "height": 24
        });
        verify(ti !== null, "ThemeIcon instantiates");
        compare(ti.status, Image.Null, "Empty ThemeIcon reports Image.Null");
        compare(ti.status, ThemeIcon.Null, "ThemeIcon.Null matches Image.Null");
        compare(ti.valid, false);

        ti.source = "org.example.missing-icon";
        compare(ti.status, Image.Error, "Unresolved ThemeIcon reports Image.Error");
        compare(ti.status, ThemeIcon.Error, "ThemeIcon.Error matches Image.Error");
        compare(ti.valid, false);

        ti.source = Qt.resolvedUrl("../assets/phosphor-mark.svg");
        compare(ti.status, Image.Ready, "Local file URL resolves in ThemeIcon");
        compare(ti.valid, true);

        const mark = createTemporaryObject(markComp, testCase, {
            "width": 32,
            "height": 32
        });
        verify(mark !== null, "PhosphorMark instantiates");
        compare(mark.status, Image.Ready, "PhosphorMark resolves bundled symbolic SVG");
        compare(mark.status, ThemeIcon.Ready, "ThemeIcon.Ready matches Image.Ready");
        compare(mark.valid, true);

        mark.isMask = false;
        compare(mark.status, Image.Ready, "PhosphorMark resolves bundled full-color SVG");
        compare(mark.valid, true);
    }
}
