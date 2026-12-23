// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import Phosphor.Theme
import Phosphor.Design as Design

Column {
    id: root
    required property var controller
    // The color mode of the shell: { mode, systemAvailable, setMode(mode) }, which the host owns.
    // Without it, the page sets the dark and the light mode in the store.
    property var colorMode: null
    // The compositor takes the gap between windows. Without that, the control does not show.
    property bool windowGapAvailable: false
    // The user asked for the mode of the system on this page.
    property bool _systemAsked: false
    // The user asked for a saved palette, and there is none that the shell remembers.
    signal savedPalettesRequested
    readonly property string _palette: Appearance.settings.palette
    readonly property string _source: _palette === "wallpaper" ? "wallpaper" : _palette === "library" ? "custom" : "library"
    // The four colors of the palette that can be the accent.
    readonly property var _accents: AppearanceStore.palette.accents
    readonly property string _mode: Appearance.light ? "light" : "dark"
    readonly property var _schemeNames: ({
            "auto": qsTr("Automatic"),
            "tonal-spot": qsTr("Tonal spot"),
            "content": qsTr("Content"),
            "vibrant": qsTr("Vibrant"),
            "expressive": qsTr("Expressive"),
            "neutral": qsTr("Neutral"),
            "monochrome": qsTr("Monochrome"),
            "rainbow": qsTr("Rainbow"),
            "fruit-salad": qsTr("Fruit salad")
        })
    readonly property var _tintNames: ({
            "off": qsTr("Off"),
            "low": qsTr("Low"),
            "medium": qsTr("Medium"),
            "high": qsTr("High")
        })
    readonly property var _fonts: [
        {
            value: "",
            text: qsTr("Default")
        }
    ].concat(AppearanceLibrary.fonts.map(font => ({
                value: font,
                text: font
            })))
    spacing: Design.Metrics.gapLoose

    function chooseSource(source: string): void {
        if (source === "custom" && Object.keys(Appearance.settings.libraryPalette).length === 0) {
            root.savedPalettesRequested();
            return;
        }
        AppearanceStore.choosePaletteSource(source);
        const walls = Appearance.settings.wallpapers;
        const wall = walls[root.controller.selectedScreen] || walls[""];
        if (source === "wallpaper" && wall)
            AppearanceLibrary.chooseWallpaper(wall.path, root.controller.selectedScreen, wall.fit);
    }
    function setMode(mode: string): void {
        if (root.colorMode)
            root.colorMode.setMode(mode);
        else
            AppearanceStore.setValue("colorMode", mode);
    }
    // Paper is the opaque material of the light mode, and Solid the one of the dark mode.
    function chooseMaterial(material: string): void {
        AppearanceStore.setValue("material", material === "glass" ? "glass" : "solid");
        const mode = material === "paper" ? "light" : material === "solid" ? "dark" : _mode;
        if (mode !== _mode)
            setMode(mode);
    }

    LookCard {
        text: qsTr("Color and accent")
        LookChoice {
            objectName: "colorModeRow"
            text: qsTr("Color mode")
            // A saved palette has one mode, which its colors give.
            enabled: root._palette !== "library"
            options: [
                {
                    value: "dark",
                    text: qsTr("Dark")
                },
                {
                    value: "light",
                    text: qsTr("Light")
                }
            ].concat(root.colorMode && (root.colorMode.systemAvailable || root.colorMode.mode === "system") ? [
                {
                    value: "system",
                    text: qsTr("Follow system")
                }
            ] : [])
            value: enabled && root.colorMode ? root.colorMode.mode : root._mode
            onPicked: mode => {
                root._systemAsked = mode === "system";
                root.setMode(mode);
            }
        }
        LookText {
            objectName: "colorModeError"
            width: parent.width
            // The state of the system counts only for a shell that follows it.
            visible: text !== "" && (root._systemAsked || root.colorMode.mode === "system")
            text: root.colorMode && root.colorMode.error !== AppearanceStore.error ? root.colorMode.error || "" : ""
            size: Design.Metrics.textLabel
            muted: true
        }
        LookChoice {
            objectName: "paletteRow"
            text: qsTr("Palette source")
            options: [
                {
                    value: "library",
                    text: qsTr("Library")
                },
                {
                    value: "wallpaper",
                    text: qsTr("Wallpaper")
                },
                {
                    value: "custom",
                    text: qsTr("Custom")
                }
            ]
            value: root._source
            onPicked: source => root.chooseSource(source)
        }
        Design.SettingRow {
            text: qsTr("Accent color")
            LookSwatches {
                objectName: "accentColors"
                label: qsTr("Accent color")
                // The default palette has the brand colors. Another palette has its own four colors.
                options: [["blue", qsTr("Blue")], ["cyan", qsTr("Cyan")], ["purple", qsTr("Purple")], ["rose", qsTr("Rose")]].map((entry, index) => ({
                            value: entry[0],
                            name: root._palette === "spectrum" ? entry[1] : qsTr("Color %1 of the palette").arg(index + 1),
                            color: root._accents[index]
                        }))
                current: Appearance.settings.accent
                onChosen: accent => AppearanceStore.setValue("accent", accent)
            }
        }
        LookField {
            visible: root._palette === "wallpaper"
            text: qsTr("Color scheme")
            setting: "wallpaperScheme"
            // The values come from the store (WallpaperScheme::types()), and only the names are here.
            options: AppearanceStore.wallpaperSchemes.map(value => ({
                        value: value,
                        text: root._schemeNames[value] ?? value
                    }))
        }
        LookChoice {
            visible: root._palette === "wallpaper"
            text: qsTr("Tint of the surfaces")
            setting: "surfaceTint"
            // The tint changes the grounds only of current matugen roles of a scheme that is not
            // gray: neutral and monochrome keep their gray grounds.
            enabled: AppearanceStore.surfaceTintApplies
            options: AppearanceStore.surfaceTints.map(value => ({
                        value: value,
                        text: root._tintNames[value] ?? value
                    }))
        }
    }

    LookCard {
        text: qsTr("Surface, density and motion")
        LookMaterials {
            objectName: "materials"
            width: parent.width
            // A saved palette has one mode, so it has the opaque material of that mode only.
            options: [
                {
                    value: "glass",
                    text: qsTr("Glass"),
                    description: qsTr("Translucent shell surfaces")
                },
                {
                    value: "solid",
                    text: qsTr("Solid"),
                    description: qsTr("Opaque dark panels"),
                    enabled: root._palette !== "library" || !Appearance.light
                },
                {
                    value: "paper",
                    text: qsTr("Paper"),
                    description: qsTr("Bright opaque surfaces"),
                    enabled: root._palette !== "library" || Appearance.light
                }
            ]
            current: Appearance.settings.material === "glass" ? "glass" : Appearance.light ? "paper" : "solid"
            onChosen: material => root.chooseMaterial(material)
        }
        LookChoice {
            text: qsTr("Density")
            setting: "density"
            options: [
                {
                    value: "comfortable",
                    text: qsTr("Comfortable")
                },
                {
                    value: "compact",
                    text: qsTr("Compact")
                }
            ]
        }
        LookChoice {
            text: qsTr("Motion")
            setting: "motion"
            options: [
                {
                    value: true,
                    text: qsTr("Fluid")
                },
                {
                    value: false,
                    text: qsTr("Reduced")
                }
            ]
        }
        LookChoice {
            text: qsTr("Media visualizer")
            setting: "visualizer"
            options: [
                {
                    value: "bars",
                    text: qsTr("Bars")
                },
                {
                    value: "ribbon",
                    text: qsTr("Ribbon")
                },
                {
                    value: "halo",
                    text: qsTr("Halo")
                },
                {
                    value: "off",
                    text: qsTr("Off")
                }
            ]
        }
        LookToggle {
            text: qsTr("Notification previews")
            setting: "notificationPreviews"
        }
    }

    LookCard {
        text: qsTr("Shape")
        LookToggle {
            text: qsTr("Glow at the edges")
            setting: "glow"
        }
        LookRange {
            text: qsTr("Radius of the corners")
            setting: "radius"
            minimum: 4
        }
        LookRange {
            objectName: "windowGapRow"
            visible: root.windowGapAvailable
            text: qsTr("Gap between windows")
            setting: "gap"
            minimum: 0
            maximum: Math.max(48, Appearance.gap)
        }
    }

    LookCard {
        text: qsTr("Text and focus")
        LookField {
            text: qsTr("Interface font")
            setting: "uiFont"
            options: root._fonts
        }
        LookField {
            text: qsTr("Font of numbers and time")
            setting: "monoFont"
            options: root._fonts
        }
        LookRange {
            text: qsTr("Text size")
            setting: "textScale"
            minimum: 90
            maximum: 115
            unit: "%"
        }
        Design.SettingRow {
            text: qsTr("Focus color")
            LookSwatches {
                objectName: "focusColors"
                label: qsTr("Focus color")
                // The first choice follows the palette (its secondary role). The others use a color of
                // the spectrum. The chosen one shows the focus that the shell draws, which keeps its
                // contrast.
                options: [-1, 0, 1, 2, 3].map(stop => {
                    const tone = Appearance.settings.focusStop === stop ? Appearance.focus : stop >= 0 ? Appearance.spectrum[stop] : AppearanceStore.roles.secondary ?? Appearance.accent;
                    return {
                        value: stop,
                        name: stop < 0 ? qsTr("Use the color of the theme for focus") : qsTr("Use color %1 for focus").arg(stop + 1),
                        color: tone,
                        text: stop < 0 ? qsTr("Auto", "Short label on a small swatch: the focus color follows the theme") : "",
                        ink: AppearanceStore.contrast(Appearance.text, tone) >= AppearanceStore.contrast(Appearance.recess, tone) ? Appearance.text : Appearance.recess
                    };
                })
                current: Appearance.settings.focusStop
                onChosen: stop => AppearanceStore.setValue("focusStop", stop)
            }
        }
    }

    LookCard {
        text: qsTr("Notifications and lock screen")
        LookChoice {
            text: qsTr("Order of notifications")
            setting: "notificationGrouping"
            options: [
                {
                    value: "app",
                    text: qsTr("By app")
                },
                {
                    value: "time",
                    text: qsTr("By time")
                }
            ]
        }
        LookChoice {
            text: qsTr("Lock screen layout")
            setting: "lockLayout"
            options: [
                {
                    value: "centered",
                    text: qsTr("Centered")
                },
                {
                    value: "split",
                    text: qsTr("Beside the clock")
                }
            ]
        }
        LookToggle {
            text: qsTr("Media on the lock screen")
            setting: "lockMedia"
        }
        LookToggle {
            text: qsTr("Notification count on the lock screen")
            setting: "lockNotifications"
        }
    }
}
