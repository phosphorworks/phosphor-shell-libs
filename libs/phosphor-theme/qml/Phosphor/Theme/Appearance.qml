// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma Singleton
import QtQuick

QtObject {
    readonly property var settings: AppearanceStore.values
    readonly property var _palette: AppearanceStore.palette
    // The mode of the roles, with the same test as Phosphor.Design's Theme.dark.
    readonly property bool light: AppearanceStore.light
    readonly property bool compact: settings.density === "compact"
    readonly property bool bottom: settings.edge === "bottom"
    readonly property bool drawerFused: settings.drawerFused !== false
    readonly property bool dockEnabled: settings.dockEnabled === true
    readonly property string dockEdge: settings.dockEdge || "bottom"
    readonly property int dockIconSize: settings.dockIconSize || 40
    readonly property real dockMagnify: (settings.dockMagnify ?? 140) / 100
    readonly property string dockAutoHide: settings.dockAutoHide || "never"
    readonly property bool dockDownloads: settings.dockDownloads
    readonly property bool dockTrash: settings.dockTrash
    readonly property string appsScope: settings.appsScope || "all"
    readonly property string appsGrouping: settings.appsGrouping || "app"
    readonly property bool appsNames: settings.appsNames !== false
    readonly property bool appsIndicators: settings.appsIndicators !== false
    readonly property bool appsFocusPill: settings.appsFocusPill !== false
    readonly property bool appsBadges: settings.appsBadges !== false
    readonly property bool appsCounts: settings.appsCounts !== false
    readonly property bool appsLively: settings.appsLively !== false
    readonly property bool appsLines: settings.appsLines !== false
    readonly property list<string> pinnedApps: settings.pinnedApps || []
    readonly property bool glass: settings.material === "glass"
    readonly property bool glow: settings.glow
    readonly property bool motion: settings.motion && !Motion.reducedMotion
    readonly property string notificationGrouping: settings.notificationGrouping
    readonly property bool notificationPreviews: settings.notificationPreviews
    readonly property string lockLayout: settings.lockLayout
    readonly property bool lockMedia: settings.lockMedia
    readonly property bool lockNotifications: settings.lockNotifications
    readonly property bool media: settings.media
    readonly property string visualizer: settings.visualizer
    readonly property int radius: settings.radius
    readonly property int gap: settings.gap
    readonly property int padding: compact ? 16 : 22
    // The height of the bar in Phosphor.Design. This module cannot read it there: a test of the
    // shell widgets compares the two.
    readonly property int barHeight: compact ? 36 : 44
    readonly property int rowHeight: compact ? 43 : 52
    readonly property int panelWidth: 364
    readonly property color text: _palette.text
    readonly property color muted: _palette.muted
    readonly property int barInset: settings.barInset
    readonly property real textScale: settings.textScale / 100
    // The space between the bar and the edge of the screen that it is on. The sides are 2 px wider,
    // as in the shell body of Phosphor.Design, so that the space looks equal at the corners.
    readonly property int barOffset: Math.max(0, barInset - 2)
    readonly property real surfaceOpacity: _palette.opacity
    // The color of a translucent surface: the surface at surfaceOpacity. Only with the wallpaper
    // palette, its lightness moves for the wallpaper behind it so that text keeps its contrast.
    readonly property color glassSurface: _palette.glass
    readonly property color surface: _palette.surface
    readonly property color card: _palette.card
    readonly property color recess: _palette.recess
    readonly property color outline: _palette.outline
    // The colors of a mark in one of the stops: text, an icon, a line of a chart.
    readonly property list<color> stops: _palette.stops
    // The spectrum, for an edge and the visualizer: Theme.spectrum of Phosphor.Design. In the light
    // mode of the default palette it is brighter than the stops.
    readonly property list<color> spectrum: stops.map((stop, index) => AppearanceStore.roles["brand_stop_" + index] ?? stop)
    // The wallpaper of the desktop that the wallpaper palette follows: the wallpaper of all
    // displays, else the first wallpaper of a display.
    readonly property string primaryWallpaper: AppearanceStore.primaryWallpaper
    // The four colors that the wallpaper palette takes from a wallpaper. With matugen roles for
    // that wallpaper they are its primary, secondary, tertiary and key color (the stops, when the
    // shell uses that palette). Otherwise null, and the picker shows the colors it found in the
    // image.
    function wallpaperStops(path: string): var {
        const scheme = settings.wallpaperPalette || {};
        // The roles count only for the scheme setting that made them.
        if (!path || scheme.path !== path || scheme.scheme !== settings.wallpaperScheme)
            return null;
        if (settings.palette === "wallpaper")
            return stops;
        const tokens = scheme[light ? "light" : "dark"] || {};
        return ["primary", "secondary", "tertiary", "source_color"].map(role => tokens[role]);
    }
    // The primary role of the palette. Phosphor.Design's Theme.accent has the same value.
    readonly property color accent: _palette.accent
    // The status colors keep their meaning: danger is red, success green, warning amber. A host
    // that also loads Phosphor.Design binds them to Design.Theme's danger, success and warning,
    // which turn toward the palette and keep their contrast. Without that binding, they are the
    // roles of the palette, else the brand colors of the mode.
    readonly property var _roles: AppearanceStore.roles
    property color danger: _roles.danger ?? _roles.error ?? (light ? "#D80941" : "#F43F5E")
    property color success: _roles.success ?? (light ? "#027C56" : "#34D399")
    property color warning: _roles.warning ?? (light ? "#B15103" : "#FBBF24")
    // The focus ring and the drop target. A host that loads Phosphor.Design binds them to
    // Design.Theme's focus and target, which follow the focus choice and keep 3:1 on the grounds.
    // Without that binding, they are the roles of the palette: its secondary and tertiary.
    property color focus: _roles.focus ?? _roles.secondary ?? text
    property color target: _roles.target ?? _roles.tertiary ?? stops[2]
    readonly property list<int> _windowOrder: [0, 2, 3, 1]
    function windowColor(index: int): color {
        return stops[_windowOrder[Math.max(0, index) % 4]];
    }
    function at(position: real): color {
        const scaled = Math.max(0, Math.min(1, position)) * 3;
        const i = Math.min(2, Math.floor(scaled));
        return Qt.tint(stops[i], Qt.alpha(stops[i + 1], scaled - i));
    }
}
