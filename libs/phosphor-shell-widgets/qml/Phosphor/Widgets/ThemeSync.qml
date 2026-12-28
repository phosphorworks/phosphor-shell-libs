// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import Phosphor.Design as Design
import Phosphor.Theme
import QtQuick

// Phosphor.Widgets.ThemeSync, the bindings between the appearance store and
// Phosphor.Design. A shell, each preview that stands in for it and each
// example holds one, so a Phosphor.Design surface and a shell surface show
// the same colors, focus, motion and metrics everywhere. Without it,
// Appearance.focus is the raw palette role and the focus choice of the user
// has no effect.
//
//   ThemeSync { reducedMotion: platformReducedMotion }
Item {
    id: root
    // The reduced-motion preference of the platform. The host gives it: a
    // library has no access to the platform setting.
    property bool reducedMotion: false
    // Sync reduced motion and design tokens into both Phosphor.Theme and
    // Phosphor.Design so every surface follows the persisted appearance store.
    Binding {
        target: Motion
        property: "reducedMotion"
        value: root.reducedMotion || !Appearance.settings.motion
    }
    Binding {
        target: Design.Motion
        property: "reduced"
        value: root.reducedMotion || !Appearance.settings.motion
    }
    Binding {
        target: Design.Theme
        property: "scheme"
        value: Appearance.light ? "light" : "dark"
    }
    Binding {
        target: Design.Theme
        property: "glow"
        value: Appearance.glow
    }
    Binding {
        target: Design.Theme
        property: "material"
        value: Appearance.glass ? "glass" : "solid"
    }
    // One source of color: the roles of the appearance. Every Phosphor.Design
    // surface retints with the shell's own colors, and the shell's focus
    // choice (-1 follows the theme) picks the focus color.
    Binding {
        target: Design.Theme
        property: "palette"
        value: AppearanceStore.roles
    }
    // The holder of the appearance store is the source of the colors, so
    // it does not follow the appearance that a desktop shell publishes. A
    // shell publishes only what it saved, and its preview must stay live.
    Binding {
        target: Design.Theme
        property: "followDesktop"
        value: false
    }
    Binding {
        target: Design.Theme
        property: "focusStop"
        value: Appearance.settings.focusStop
    }
    Binding {
        target: Design.Theme
        property: "backdropLuminance"
        value: AppearanceStore.backdropLuminance
    }
    Binding {
        target: Design.Theme
        property: "backdropLuminanceLow"
        value: AppearanceStore.backdropLuminanceLow
    }
    Binding {
        target: Design.Theme
        property: "backdropLuminanceHigh"
        value: AppearanceStore.backdropLuminanceHigh
    }
    // One glass: the Phosphor.Design surfaces take the opacity of the shell.
    Binding {
        target: Design.Theme
        property: "glassOpacity"
        value: Appearance.surfaceOpacity
    }
    // The status colors, the focus and the drop target of the shell are
    // Design.Theme's: harmonized with the palette and checked for contrast.
    // The focus follows the focus choice of the shell.
    Binding {
        target: Appearance
        property: "focus"
        value: Design.Theme.focus
    }
    Binding {
        target: Appearance
        property: "target"
        value: Design.Theme.target
    }
    Binding {
        target: Appearance
        property: "danger"
        value: Design.Theme.danger
    }
    Binding {
        target: Appearance
        property: "success"
        value: Design.Theme.success
    }
    Binding {
        target: Appearance
        property: "warning"
        value: Design.Theme.warning
    }
    Binding {
        target: Design.Metrics
        property: "corners"
        value: Appearance.radius
    }
    // One owner of the text size: each size of Metrics follows it, so a surface takes a size from
    // Metrics and never multiplies it.
    Binding {
        target: Design.Metrics
        property: "textScale"
        value: Appearance.textScale
    }
    // One owner of the fonts: Phosphor.Design takes the families that the user
    // selected, and the shell shows the faces that it gives back. An empty or a
    // missing family is the bundled font of the design.
    Binding {
        target: Design.Metrics
        property: "uiFont"
        value: AppearanceStore.values.uiFont
    }
    Binding {
        target: Design.Metrics
        property: "monoFont"
        value: AppearanceStore.values.monoFont
    }
    Binding {
        target: Tokens
        property: "font_family_ui"
        value: Design.Metrics.fontUi
    }
    Binding {
        target: Tokens
        property: "font_family_mono"
        value: Design.Metrics.fontMono
    }
    Binding {
        target: Tokens
        property: "font_weight_demibold"
        value: Design.Metrics.weightStrong
    }
    Binding {
        target: Design.Metrics
        property: "density"
        value: Appearance.compact ? "compact" : "comfortable"
    }
}
