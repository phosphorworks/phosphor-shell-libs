// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Theme has one accessor for each token of the built-in palette. A token
// without an accessor is not reachable from QML, and an accessor without a
// token shows the magenta of a missing token. The roles of the appearance
// (AppearanceStore.roles) overlay the tokens of the store.

import QtQuick
import QtTest
import Phosphor.Theme

TestCase {
    id: testCase

    name: "ThemeRoles"

    function test_each_token_of_the_default_palette_has_an_accessor() {
        const palette = Theme.paletteStore.palette;
        const names = Object.keys(palette);
        // The 50 Material 3 roles, the 7 status colors and the 4 brand stops.
        compare(names.length, 61);
        for (const name of names) {
            verify(Theme[name] !== undefined, name + " has no accessor");
            // A palette without a tint of its own takes its primary.
            const token = Theme.palette[name] !== undefined ? Theme.palette[name] : Theme.primary;
            verify(Qt.colorEqual(Theme[name], token), name + " does not read its token");
        }
        // A role of the appearance wins over the token of the store.
        // The roles also give their mode, a bool and not a color.
        compare(typeof AppearanceStore.roles.dark, "boolean");
        for (const name of Object.keys(AppearanceStore.roles).filter(name => name !== "dark"))
            verify(Qt.colorEqual(Theme.palette[name], AppearanceStore.roles[name]), name + " is not the role of the appearance");
    }

    function test_no_color_accessor_shows_the_missing_token_color() {
        const skip = ["missingTokenColor"];
        let checked = 0;
        for (const name in Theme) {
            if (skip.includes(name) || name.startsWith("_") || typeof Theme[name] !== "object")
                continue;
            const value = Theme[name];
            // A color value has the r, g, b and a channels.
            if (value === null || value.r === undefined || value.a === undefined)
                continue;
            verify(!Qt.colorEqual(value, Theme.missingTokenColor), name + " reads a token that the default palette does not have");
            ++checked;
        }
        compare(checked, 61);
    }

    function test_a_library_palette_without_a_tint_takes_its_own_primary() {
        // The store has surface_tint. A palette that has no tint must not keep
        // the tint of the store below: the shell palettes follow their primary.
        const original = Theme.surface_tint;
        verify(Theme.paletteStore.palette.surface_tint !== undefined);
        verify(Qt.colorEqual(original, Theme.primary));
        verify(AppearanceStore.beginPreview());
        try {
            verify(AppearanceStore.setLibraryPalette("Sand", {
                "surface": "#f4efe6",
                "primary": "#8a5a2b"
            }));
            verify(Qt.colorEqual(Theme.primary, "#8a5a2b"));
            verify(Qt.colorEqual(Theme.surface_tint, "#8a5a2b"));
            // A palette with a tint of its own keeps it.
            verify(AppearanceStore.setLibraryPalette("Sand", {
                "surface": "#f4efe6",
                "primary": "#8a5a2b",
                "surface_tint": "#2b5a8a"
            }));
            verify(Qt.colorEqual(Theme.surface_tint, "#2b5a8a"));
            AppearanceStore.revertPreview();
            verify(Qt.colorEqual(Theme.surface_tint, original));
        } finally {
            AppearanceStore.endPreview();
        }
    }
}
