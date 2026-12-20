// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.Theme.Theme, color-token singleton.
// QML consumers write `Theme.primary` / `Theme.on_surface` / etc. instead
// of poking at the underlying PaletteStore by string key. Names mirror
// the canonical Phosphor palette tokens exactly (snake_case verbatim,
// matching the palette JSON wire format published at
// https://phosphor-works.org/palette/).
// Binding-tracking note. Every named accessor below indexes into the
// `palette` QVariantMap rather than calling PaletteStore.token(). The
// QML engine tracks property reads, not method calls. This binding reads
// PaletteStore.palette and AppearanceStore.values, so Theme.primary follows
// either source's changes. Calling token() would not retint live. Keep the
// index form.
// Missing-token defense: `_t(name)` returns a sentinel magenta when a
// token isn't in the active palette. A bare `palette[name]` would yield
// an invalid QColor that renders as transparent black, silently hiding
// real bugs (typo'd token names, partial matugen output). Magenta is
// loud enough to spot during development without crashing the shell.

pragma Singleton

import QtQuick

QtObject {
    id: theme

    // Direct handle on the underlying legacy store for consumers that
    // edit it. The effective colors, including Appearance selections,
    // are available through palette and the named accessors below.
    readonly property var paletteStore: PaletteStore
    // The roles of the appearance (AppearanceStore.roles, the one source of
    // the shell colors) overlay the legacy token store, so controls still
    // using Theme follow the same palette, preview and Apply/Revert
    // transaction as the rest of the shell. A token that the roles do not
    // have keeps the value of the store.
    readonly property var palette: {
        const roles = AppearanceStore.roles;
        // The status colors of the appearance, so that a control that reads Theme.error shows
        // the same red as the rest of the shell.
        const merged = Object.assign({}, PaletteStore.palette, roles, {
            "error": Appearance.danger,
            "success": Appearance.success,
            "warning": Appearance.warning
        });
        // The tint of a palette follows its own primary, not the tint of the
        // store below it. See surface_tint.
        if (roles.surface_tint === undefined)
            delete merged.surface_tint;
        return merged;
    }
    // Sentinel for a missing token. Bright magenta is impossible to
    // miss in a normally-themed surface. Exposed as a property so tests
    // and tooling can detect missing-token fallback without scraping the
    // pixel buffer.
    readonly property color missingTokenColor: "#ff00ff"
    // ─── Surfaces ────────────────────────────────────────────────────────
    // The 50 Material 3 roles follow, one accessor for each name in
    // TokenNames::MaterialRoles.
    readonly property color background: _t("background")
    readonly property color on_background: _t("on_background")
    readonly property color surface: _t("surface")
    readonly property color surface_dim: _t("surface_dim")
    readonly property color surface_bright: _t("surface_bright")
    readonly property color surface_container_lowest: _t("surface_container_lowest")
    readonly property color surface_container_low: _t("surface_container_low")
    readonly property color surface_container: _t("surface_container")
    readonly property color surface_container_high: _t("surface_container_high")
    readonly property color surface_container_highest: _t("surface_container_highest")
    readonly property color surface_variant: _t("surface_variant")
    readonly property color on_surface: _t("on_surface")
    readonly property color on_surface_variant: _t("on_surface_variant")
    // M3 surface tint: the color blended over elevated surfaces, rising
    // in opacity with elevation. M3 defaults this to the primary accent,
    // and matugen emits it as a distinct token. Prefer an explicit
    // surface_tint from the palette when present (so generated palettes
    // are honored), otherwise fall back to primary so a palette without
    // the token still tints elevation correctly. Indexes `palette`
    // directly (not _t) to keep the primary fallback instead of the
    // missing-token magenta sentinel; both reads stay binding-tracked.
    readonly property color surface_tint: palette["surface_tint"] !== undefined ? palette["surface_tint"] : primary
    readonly property color inverse_surface: _t("inverse_surface")
    readonly property color inverse_on_surface: _t("inverse_on_surface")
    // ─── Accents ─────────────────────────────────────────────────────────
    readonly property color primary: _t("primary")
    readonly property color on_primary: _t("on_primary")
    readonly property color primary_container: _t("primary_container")
    readonly property color on_primary_container: _t("on_primary_container")
    readonly property color inverse_primary: _t("inverse_primary")
    readonly property color secondary: _t("secondary")
    readonly property color on_secondary: _t("on_secondary")
    readonly property color secondary_container: _t("secondary_container")
    readonly property color on_secondary_container: _t("on_secondary_container")
    readonly property color tertiary: _t("tertiary")
    readonly property color on_tertiary: _t("on_tertiary")
    readonly property color tertiary_container: _t("tertiary_container")
    readonly property color on_tertiary_container: _t("on_tertiary_container")
    // ─── Fixed accents ───────────────────────────────────────────────────
    // A fixed role has the same value in a dark and a light scheme.
    readonly property color primary_fixed: _t("primary_fixed")
    readonly property color primary_fixed_dim: _t("primary_fixed_dim")
    readonly property color on_primary_fixed: _t("on_primary_fixed")
    readonly property color on_primary_fixed_variant: _t("on_primary_fixed_variant")
    readonly property color secondary_fixed: _t("secondary_fixed")
    readonly property color secondary_fixed_dim: _t("secondary_fixed_dim")
    readonly property color on_secondary_fixed: _t("on_secondary_fixed")
    readonly property color on_secondary_fixed_variant: _t("on_secondary_fixed_variant")
    readonly property color tertiary_fixed: _t("tertiary_fixed")
    readonly property color tertiary_fixed_dim: _t("tertiary_fixed_dim")
    readonly property color on_tertiary_fixed: _t("on_tertiary_fixed")
    readonly property color on_tertiary_fixed_variant: _t("on_tertiary_fixed_variant")
    // ─── Error ───────────────────────────────────────────────────────────
    readonly property color error: _t("error")
    readonly property color on_error: _t("on_error")
    readonly property color error_container: _t("error_container")
    readonly property color on_error_container: _t("on_error_container")
    // ─── Outline, shadow and scrim ───────────────────────────────────────
    readonly property color outline: _t("outline")
    readonly property color outline_variant: _t("outline_variant")
    readonly property color shadow: _t("shadow")
    readonly property color scrim: _t("scrim")
    // ─── Seed ────────────────────────────────────────────────────────────
    // The color that the scheme was made from.
    readonly property color source_color: _t("source_color")
    // ─── Status (ANSI 16 derived) ────────────────────────────────────────
    readonly property color success: _t("success")
    readonly property color success_bright: _t("success_bright")
    readonly property color warning: _t("warning")
    readonly property color warning_bright: _t("warning_bright")
    readonly property color error_bright: _t("error_bright")
    readonly property color info: _t("info")
    readonly property color info_bright: _t("info_bright")
    // ─── Brand gradient stops ────────────────────────────────────────────
    // cyan → blue → purple → rose. Use as `gradient` stops on accent
    // surfaces, connected-corner highlights, and shader uniforms.
    readonly property color brand_stop_0: _t("brand_stop_0")
    readonly property color brand_stop_1: _t("brand_stop_1")
    readonly property color brand_stop_2: _t("brand_stop_2")
    readonly property color brand_stop_3: _t("brand_stop_3")
    // ─── Field polarity ──────────────────────────────────────────────────
    // Whether the active palette is a dark field. A palette that gives its
    // mode (a bool "dark", as AppearanceStore.roles does) decides. Else the
    // WCAG luminance of `background` decides, as ShellPalette::isLightGround
    // does: matugen's dark schemes sit well under 0.5 and its light schemes
    // well over. Spectrum reads this to pick the dark or light brand ramp.
    readonly property bool isDark: typeof palette.dark === "boolean" ? palette.dark : _luminance(background) < 0.5
    function _luminance(c: color): real {
        const channel = v => v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4);
        return 0.2126 * channel(c.r) + 0.7152 * channel(c.g) + 0.0722 * channel(c.b);
    }

    // A color at a fraction of its own alpha, for a translucent ground that
    // a surface pack decorates. The depth goes in the color rather than the
    // item's opacity: a pack captures its anchor from below the anchor's
    // opacity node, so an opacity there is lost from the decorated output,
    // while a color alpha is part of what the pack samples.
    function depth(c: color, k: real): color {
        return Qt.rgba(c.r, c.g, c.b, c.a * k);
    }

    // Token accessor with a loud-magenta fallback. Inline helper so
    // every accessor below stays a one-liner that reads naturally.
    function _t(name) {
        const v = palette[name];
        return v !== undefined ? v : theme.missingTokenColor;
    }
}
