// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// ThemeSync gives the shell the focus of Phosphor.Design, and the focus
// choice of the user reaches it.
import QtQuick
import QtTest
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

TestCase {
    id: testCase
    name: "ThemeSync"

    Component {
        id: syncComponent
        ThemeSync {}
    }

    Component {
        id: messageComponent
        PanelMessage {}
    }

    // The opacity that the design has with no host, for each mode
    property var designOpacity: ({})

    // Before the first ThemeSync, because its values stay after it goes
    function initTestCase() {
        const saved = Design.Theme.scheme;
        for (const mode of ["dark", "light"]) {
            Design.Theme.scheme = mode;
            designOpacity[mode] = Design.Theme.glassOpacity;
        }
        Design.Theme.scheme = saved;
    }

    function cleanup() {
        AppearanceStore.setValue("uiFont", "");
        AppearanceStore.setValue("monoFont", "");
        AppearanceStore.setValue("focusStop", -1);
        AppearanceStore.setValue("material", "glass");
        AppearanceStore.setValue("palette", "spectrum");
        AppearanceStore.setValue("textScale", 100);
    }

    function themeColors(): var {
        const names = ["desktop", "sidebar", "surface", "card", "field", "track", "text", "muted", "ink", "line", "hover", "shade", "accent", "selected", "focus", "target", "danger", "success", "warning", "logo", "shellSurface"];
        return names.map(name => name + " " + Design.Theme[name]).concat(Array.from(Design.Theme.spectrum).map(String));
    }

    // The default palette is the brand: with the roles of the shell, each
    // color of the design is the one that the theme has with no palette.
    function test_theDefaultPaletteIsTheDesign_data() {
        return [
            {
                tag: "dark"
            },
            {
                tag: "light"
            }
        ];
    }
    function test_theDefaultPaletteIsTheDesign(data) {
        compare(AppearanceStore.values.palette, "spectrum");
        verify(AppearanceStore.setValue("colorMode", data.tag));
        const sync = createTemporaryObject(syncComponent, testCase);
        compare(Design.Theme.dark, data.tag === "dark");
        const shell = themeColors();
        // The lines of the shell's own surfaces are the lines of the design.
        verify(Qt.colorEqual(Appearance.outline, Design.Theme.line), Appearance.outline + " " + Design.Theme.line);
        verify(Qt.colorEqual(Appearance.accent, Design.Theme.accent));
        // In the dark mode, the opacity of the design (Theme.glassOpacity), which ThemeSync
        // replaces. Light glass is almost opaque, so that a dark wallpaper does not make it gray.
        fuzzyCompare(Appearance.surfaceOpacity, data.tag === "dark" ? 0.93 : 0.99, 0.001);
        fuzzyCompare(Appearance.surfaceOpacity, designOpacity[data.tag], 0.001);
        if (data.tag === "light") {
            // A resting button stays visible on a panel above a black wallpaper.
            const seen = Qt.tint("black", Design.Theme.shellSurface);
            verify(seen.hslLightness > Design.Theme.field.hslLightness, "the button on " + seen);
            verify(Design.Theme.contrast(Design.Theme.field, seen) >= 1.07, "the button on " + seen);
        }
        compare(Array.from(Appearance.spectrum).map(String), Array.from(Design.Theme.spectrum).map(String));
        verify(Qt.colorEqual(Appearance.glassSurface, Design.Theme.shellSurface));
        compare(Array.from(Appearance.stops).map(String), [Design.Theme.cyan, Design.Theme.blue, Design.Theme.purple, Design.Theme.rose].map(String));
        // The bindings of ThemeSync go first, so that the theme can be the
        // one of the guide.
        sync.destroy();
        wait(0);
        Design.Theme.palette = {};
        Design.Theme.scheme = data.tag;
        compare(shell, themeColors());
    }

    function test_theFocusChoiceReachesTheShell() {
        createTemporaryObject(syncComponent, testCase);
        verify(Qt.colorEqual(Appearance.focus, Design.Theme.focus));
        verify(Qt.colorEqual(Appearance.target, Design.Theme.target));
        compare(Design.Theme.palette, AppearanceStore.roles);
        const auto = Qt.color(Appearance.focus.toString());
        verify(AppearanceStore.setValue("focusStop", 2));
        compare(Design.Theme.focusStop, 2);
        verify(Qt.colorEqual(Appearance.focus, Design.Theme.focus));
        verify(!Qt.colorEqual(Appearance.focus, auto), "the focus choice changes the focus of the shell");
    }

    function compareFonts(ui, mono) {
        compare(Design.Metrics.fontUi, ui);
        compare(Design.Metrics.fontMono, mono);
        compare(Tokens.font_family_ui, Design.Metrics.fontUi);
        compare(Tokens.font_family_mono, Design.Metrics.fontMono);
        compare(Tokens.font_weight_demibold, Design.Metrics.weightStrong);
    }

    // The fonts that the user selected reach the shell and the design at once,
    // and both always show the same faces.
    function test_theFontsOfTheUserReachBothModules() {
        createTemporaryObject(syncComponent, testCase);
        compareFonts("Manrope", "JetBrains Mono");
        // The bundled fonts, one for the other: no other font is sure to be
        // there on each computer.
        verify(AppearanceStore.setValue("uiFont", "JetBrains Mono"));
        compareFonts("JetBrains Mono", "JetBrains Mono");
        verify(AppearanceStore.setValue("monoFont", "Manrope"));
        compareFonts("JetBrains Mono", "Manrope");
        // A family that is not installed is the bundled font.
        verify(AppearanceStore.setValue("uiFont", "Phosphor No Such Font"));
        verify(AppearanceStore.setValue("monoFont", "Phosphor No Such Font"));
        compareFonts("Manrope", "JetBrains Mono");
        verify(AppearanceStore.setValue("uiFont", ""));
        verify(AppearanceStore.setValue("monoFont", ""));
        compareFonts("Manrope", "JetBrains Mono");
    }

    // The text size that the user selected reaches each size of the design one time.
    function test_theTextSizeOfTheUserReachesTheDesign() {
        createTemporaryObject(syncComponent, testCase);
        const names = ["textCaption", "textLabel", "textBody", "textRow", "textHeading", "textTitle", "textDisplay", "lineBody"];
        for (const percent of [100, 90, 115, 100]) {
            verify(AppearanceStore.setValue("textScale", percent));
            compare(Design.Metrics.textScale, percent / 100);
            for (const name of names)
                compare(Design.Metrics[name], Design.Metrics.textSize(name, percent / 100), name + " at " + percent);
        }
        compare(Design.Metrics.textBody, 13);
    }

    // The message of a panel stands for the texts that take their size from the design.
    function test_aTextIsNotScaledTwice() {
        createTemporaryObject(syncComponent, testCase);
        const message = createTemporaryObject(messageComponent, testCase);
        for (const [percent, size] of [[100, 13], [90, 12], [115, 15]]) {
            verify(AppearanceStore.setValue("textScale", percent));
            compare(message.font.pixelSize, size);
        }
    }

    // Phosphor.Theme cannot read the measures of Phosphor.Design, so it has the
    // height of the bar as a second number.
    function test_theBarHasTheHeightOfTheDesign() {
        createTemporaryObject(syncComponent, testCase);
        const saved = Appearance.settings.density;
        for (const density of ["comfortable", "compact"]) {
            verify(AppearanceStore.setValue("density", density));
            compare(Design.Metrics.density, density);
            compare(Appearance.barHeight, Design.Metrics.barHeight);
        }
        AppearanceStore.setValue("density", saved);
    }

    // The holder of the store is the source of the colors: the theme does
    // not follow a desktop shell while it holds one.
    function test_theHolderOfTheStoreDoesNotFollowTheDesktop() {
        // The default of a host with no ThemeSync. A ThemeSync of an earlier
        // test keeps its values after it goes, as a Binding does.
        Design.Theme.followDesktop = true;
        createTemporaryObject(syncComponent, testCase);
        verify(!Design.Theme.followDesktop);
    }

    // The reduced motion of the host reaches both motion singletons.
    function test_theReducedMotionOfTheHostReachesBothThemes() {
        verify(AppearanceStore.setValue("motion", true));
        const sync = createTemporaryObject(syncComponent, testCase);
        verify(!Motion.reducedMotion);
        verify(!Design.Motion.reduced);
        sync.reducedMotion = true;
        verify(Motion.reducedMotion);
        verify(Design.Motion.reduced);
        sync.reducedMotion = false;
    }
}
