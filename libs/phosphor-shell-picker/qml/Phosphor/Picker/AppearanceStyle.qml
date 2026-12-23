// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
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
    readonly property string _palette: Appearance.settings.palette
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
    spacing: Design.Metrics.gapSection

    function choosePalette(name: string): void {
        if (name === "library" && Appearance.settings.libraryPaletteName === "") {
            root.controller.page = "palettes";
            return;
        }
        AppearanceStore.setValue("palette", name);
        const walls = Appearance.settings.wallpapers;
        const wall = walls[root.controller.selectedScreen] || walls[""];
        if (name === "wallpaper" && wall)
            AppearanceLibrary.chooseWallpaper(wall.path, root.controller.selectedScreen, wall.fit);
    }

    Design.SettingSection {
        text: qsTr("Color and accent")
        Design.SettingGroup {
            width: parent.width
            LookChoice {
                objectName: "colorModeRow"
                text: qsTr("Color mode")
                // A palette from the list has one mode, which its colors give.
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
                value: enabled && root.colorMode ? root.colorMode.mode : Appearance.light ? "light" : "dark"
                onPicked: mode => {
                    root._systemAsked = mode === "system";
                    if (root.colorMode)
                        root.colorMode.setMode(mode);
                    else
                        AppearanceStore.setValue("colorMode", mode);
                }
            }
            LookText {
                objectName: "colorModeError"
                width: parent.width
                // The state of the system counts only for a shell that follows it.
                visible: text !== "" && (root._systemAsked || root.colorMode.mode === "system")
                bottomPadding: Design.Metrics.space8
                text: root.colorMode && root.colorMode.error !== AppearanceStore.error ? root.colorMode.error || "" : ""
                size: Design.Metrics.textLabel
                muted: true
            }
            LookChoice {
                objectName: "paletteRow"
                text: qsTr("Palette source")
                options: [
                    {
                        value: "spectrum",
                        text: qsTr("Phosphor")
                    },
                    {
                        value: "wallpaper",
                        text: qsTr("Wallpaper")
                    },
                    {
                        value: "ember",
                        text: qsTr("Ember")
                    },
                    {
                        value: "library",
                        text: qsTr("From the list")
                    }
                ]
                value: root._palette
                onPicked: name => root.choosePalette(name)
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
            Design.SettingRow {
                text: qsTr("Focus color")
                Row {
                    spacing: Design.Metrics.space10
                    Accessible.role: Accessible.Grouping
                    Accessible.name: qsTr("Focus color")
                    // The first choice follows the theme (its secondary role). The others use a color of
                    // the spectrum.
                    Repeater {
                        model: 5
                        T.AbstractButton {
                            id: swatch
                            required property int index
                            readonly property int stop: index - 1
                            readonly property bool chosen: Appearance.settings.focusStop === stop
                            // The chosen swatch shows the focus that the shell draws, which keeps its
                            // contrast. The others show the color that they start from.
                            readonly property color tone: chosen ? Appearance.focus : stop >= 0 ? Appearance.spectrum[stop] : AppearanceStore.roles.secondary ?? Appearance.accent
                            objectName: "focusSwatch" + stop
                            width: stop < 0 ? Math.max(Design.Metrics.targetMin, auto.implicitWidth + 2 * Design.Metrics.space10) : Design.Metrics.targetMin
                            height: Design.Metrics.targetMin
                            Accessible.role: Accessible.RadioButton
                            Accessible.checkable: true
                            Accessible.checked: chosen
                            Accessible.name: stop < 0 ? qsTr("Use the color of the theme for focus") : qsTr("Use color %1 for focus").arg(index)
                            onClicked: AppearanceStore.setValue("focusStop", stop)
                            background: Rectangle {
                                radius: swatch.chosen ? Design.Metrics.radiusInner : height / 2
                                color: swatch.tone
                                border.width: swatch.chosen ? Design.Metrics.focusWidth : 0
                                border.color: Design.Theme.text
                                Design.FocusRing {
                                    target: swatch
                                    around: parent.radius
                                }
                            }
                            contentItem: Item {
                                LookText {
                                    id: auto
                                    anchors.centerIn: parent
                                    visible: swatch.stop < 0
                                    text: qsTr("Auto", "Short label on a small swatch: the focus color follows the theme")
                                    size: Design.Metrics.textCaption
                                    strong: true
                                    wrapMode: Text.NoWrap
                                    // The label takes the ink of the two with more contrast on the swatch.
                                    color: AppearanceStore.contrast(Appearance.text, swatch.tone) >= AppearanceStore.contrast(Appearance.recess, swatch.tone) ? Appearance.text : Appearance.recess
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Design.SettingSection {
        text: qsTr("Surface, density and motion")
        Design.SettingGroup {
            width: parent.width
            LookChoice {
                objectName: "materialRow"
                text: qsTr("Material")
                setting: "material"
                options: [
                    {
                        value: "glass",
                        text: qsTr("Glass")
                    },
                    {
                        value: "solid",
                        text: qsTr("Solid")
                    }
                ]
            }
            LookToggle {
                text: qsTr("Glow at the edges")
                setting: "glow"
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
        }
    }

    Design.SettingSection {
        text: qsTr("Text")
        Design.SettingGroup {
            width: parent.width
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
        }
    }

    Design.SettingSection {
        text: qsTr("Notifications and lock screen")
        Design.SettingGroup {
            width: parent.width
            LookToggle {
                text: qsTr("Notification previews")
                setting: "notificationPreviews"
            }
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
}
