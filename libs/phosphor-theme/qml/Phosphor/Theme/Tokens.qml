// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.Theme.Tokens, non-color design tokens.
// Spacing, radius, elevation, and typography. These do NOT change per
// wallpaper or matugen run. The canonical Phosphor palette page leaves
// them undefined, so we own the values. M3 defaults with adjustments
// for the "large rounding, generous spacing" aesthetic agreed in the
// mockup conventions.

pragma Singleton

import QtQuick

QtObject {
    // ─── Spacing scale ───────────────────────────────────────────────────
    // M3 uses a 4 dp baseline. We follow that. Every gap, padding, or
    // margin in shell QML must be one of these values rather than a
    // one-off pixel count.
    readonly property int spacing_xxs: 2
    readonly property int spacing_xs: 4
    readonly property int spacing_s: 8
    readonly property int spacing_m: 12
    readonly property int spacing_l: 16
    readonly property int spacing_xl: 24
    readonly property int spacing_xxl: 32
    readonly property int spacing_xxxl: 48
    // ─── Radius scale ────────────────────────────────────────────────────
    // M3 defines extra_small → extra_large + full pill. The shell biases
    // toward 16-24 px on cards/popouts to match the mockup baseline.
    readonly property int radius_none: 0
    readonly property int radius_xs: 4
    readonly property int radius_s: 8
    readonly property int radius_m: 12
    readonly property int radius_l: 16
    readonly property int radius_xl: 24
    readonly property int radius_xxl: 32
    readonly property int radius_full: 9999
    // Shell chrome follows the persisted appearance independently of settings pages.
    readonly property int radius_edge: Math.min(10, Appearance.radius)
    readonly property int radius_tile: Math.max(4, Appearance.radius - 5)
    readonly property int radius_container: Appearance.radius
    readonly property int radius_mini: 3
    // ─── Elevation (per tier) ────────────────────────────────────────────
    // Settings pages only. Shell chrome carries no drop shadow (R2): depth
    // there is a stroke and a ground step, so elevation_1..5 are forbidden
    // on shell chrome. Both halves of the M3 elevation system live here so
    // a retune touches one place: y/blur/opacity describe the drop shadow a
    // settings-page host may render, and tint is the surface-tint overlay
    // opacity (applied by PhosphorCard over the base container color). M3
    // levels 0 through 5.
    readonly property var elevation_0: ({
            "y": 0,
            "blur": 0,
            "opacity": 0,
            "tint": 0.0
        })
    readonly property var elevation_1: ({
            "y": 1,
            "blur": 3,
            "opacity": 0.15,
            "tint": 0.05
        })
    readonly property var elevation_2: ({
            "y": 2,
            "blur": 6,
            "opacity": 0.18,
            "tint": 0.08
        })
    readonly property var elevation_3: ({
            "y": 6,
            "blur": 12,
            "opacity": 0.22,
            "tint": 0.11
        })
    readonly property var elevation_4: ({
            "y": 8,
            "blur": 24,
            "opacity": 0.25,
            "tint": 0.12
        })
    readonly property var elevation_5: ({
            "y": 12,
            "blur": 32,
            "opacity": 0.3,
            "tint": 0.14
        })
    // ─── Typography ──────────────────────────────────────────────────────
    // Font-family is the system default. The shell respects the user's
    // system font choice rather than a hardcoded face. Size and weight
    // are tokenized so widgets bind these instead of opening every Text
    // delegate to tune sizes.
    readonly property string font_family: Qt.application.font.family
    // Shell chrome faces, for the interface and for every value. The choice has
    // one owner, Metrics of Phosphor.Design, and Phosphor.Widgets.ThemeSync
    // gives its faces to these tokens. This module does not know the design, so
    // a program with no ThemeSync shows the fonts of the system here.
    property string font_family_ui: Qt.application.font.family
    property string font_family_mono: "monospace"
    readonly property int font_size_display_l: Math.round(32 * AppearanceStore.values.textScale / 100)
    readonly property int font_size_display_m: Math.round(24 * AppearanceStore.values.textScale / 100)
    readonly property int font_size_display_s: Math.round(20 * AppearanceStore.values.textScale / 100)
    readonly property int font_size_title_l: Math.round(18 * AppearanceStore.values.textScale / 100)
    readonly property int font_size_title_m: Math.round(16 * AppearanceStore.values.textScale / 100)
    readonly property int font_size_title_s: Math.round(14 * AppearanceStore.values.textScale / 100)
    readonly property int font_size_body_l: Math.round(14 * AppearanceStore.values.textScale / 100)
    readonly property int font_size_body_m: Math.round(13 * AppearanceStore.values.textScale / 100)
    readonly property int font_size_body_s: Math.round(12 * AppearanceStore.values.textScale / 100)
    readonly property int font_size_label_l: Math.round(13 * AppearanceStore.values.textScale / 100)
    readonly property int font_size_label_m: Math.round(12 * AppearanceStore.values.textScale / 100)
    readonly property int font_size_label_s: Math.round(11 * AppearanceStore.values.textScale / 100)
    readonly property int font_weight_regular: Font.Normal
    readonly property int font_weight_medium: Font.Medium
    // The strong weight of the interface font, from ThemeSync too: 600, or the
    // next heavier weight of a font that has no 600.
    property int font_weight_demibold: Font.DemiBold
    readonly property int font_weight_bold: Font.Bold
    // ─── Chrome strokes and bar geometry ─────────────────────────────────
    // The 1 px inset stroke that gives every chrome surface its edge: its
    // opacity at rest and when active. The bar is a 26 px band
    // under a 2 px spectrum rail on the screen edge, 28 px in all.
    readonly property real stroke_resting: 0.35
    // A colored hairline on a bright field needs more ink.
    readonly property real stroke_resting_light: 0.55
    readonly property real stroke_active: 1.0
    // The space that the bar reserves: the space at the edge of the screen,
    // the bar, and a constant space to the windows.
    readonly property int bar_thickness: Appearance.barOffset + Appearance.barHeight + 12
    readonly property int rail_thickness: 2

    // ─── Shell surface dimensions ────────────────────────────────────────
    // The fixed extents of the shell's own surfaces, so shell.qml composes
    // them from tokens the way it already does for the bar.
    // Control-center pane opened from the bar: its width along the bar and
    // its depth away from it.
    readonly property int pane_width: 380
    readonly property int pane_depth: 460
    // The wallpaper and theme picker strip, a bottom panel on the overlay
    // layer.
    readonly property int picker_thickness: 96
    // Fallback width of the polkit prompt band when no window anchors it.
    readonly property int prompt_width: 360
}
