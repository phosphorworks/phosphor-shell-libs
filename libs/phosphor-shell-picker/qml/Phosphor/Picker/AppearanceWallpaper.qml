// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Phosphor.Theme
import Phosphor.Design as Design
import Phosphor.Style as Style

// The wallpaper. The map of the screens is at the top: the user selects a screen, and the pictures
// below are for that screen.
Column {
    id: root
    required property var controller
    // The picture that the shell draws while the user chose none.
    property Component fallbackWallpaper: null
    signal imagesRequested
    property string filter: "All"
    property string query: ""
    readonly property var screens: controller.screens
    readonly property bool several: screens.length > 1
    readonly property var assignments: Appearance.settings.wallpapers
    readonly property var assignment: assignments[controller.selectedScreen] || assignments[""] || ({})
    readonly property var library: AppearanceLibrary.wallpapers
    readonly property var wallpaper: {
        library;
        return AppearanceLibrary.wallpaper(assignment.path || "");
    }
    // The colors that the shell takes from this wallpaper.
    readonly property var colors: Appearance.wallpaperStops(assignment.path || "") || wallpaper.colors || Appearance.settings.wallpaperColors
    // The first entry is the picture of the shell, which has no path.
    readonly property var filtered: (fallbackWallpaper && filter === "All" ? [
            {
                path: "",
                name: qsTr("Default")
            }
        ] : []).concat(library.filter(wall => filter === "All" || wall.collection === filter)).filter(wall => wall.name.toLocaleLowerCase().includes(query.toLocaleLowerCase()))
    spacing: Design.Metrics.gapSection

    function choose(path: string, fit: string): void {
        if (path === "") {
            AppearanceLibrary.clearWallpaper(controller.linked ? "" : controller.selectedScreen, screens.map(screen => screen.value));
            return;
        }
        AppearanceLibrary.chooseWallpaper(path, controller.linked ? "" : controller.selectedScreen, fit || assignment.fit || "fill");
    }

    Design.ScreenMap {
        id: map
        objectName: "screenMap"
        width: parent.width
        height: 150
        visible: root.several
        label: qsTr("Screen")
        screens: root.screens.map(screen => ({
                    name: screen.value,
                    x: screen.x,
                    y: screen.y,
                    width: screen.width,
                    height: screen.height
                }))
        current: root.controller.linked ? "" : root.controller.selectedScreen
        onPicked: name => {
            current = Qt.binding(() => root.controller.linked ? "" : root.controller.selectedScreen);
            root.controller.linked = false;
            root.controller.selectedScreen = name;
        }
    }

    Column {
        width: parent.width
        spacing: Design.Metrics.gapLoose
        Row {
            width: parent.width
            spacing: Design.Metrics.gap
            LookSegmented {
                id: kinds
                anchors.verticalCenter: parent.verticalCenter
                label: qsTr("Pictures to show")
                options: [
                    {
                        value: "All",
                        text: qsTr("All")
                    },
                    {
                        value: "Abstract",
                        text: qsTr("Abstract")
                    },
                    {
                        value: "Nature",
                        text: qsTr("Nature")
                    },
                    {
                        value: "Added",
                        text: qsTr("Added")
                    }
                ]
                current: root.filter
                onChosen: kind => root.filter = kind
            }
            Design.SearchField {
                id: search
                width: Math.max(140, parent.width - kinds.width - parent.spacing)
                placeholderText: qsTr("Search wallpapers")
                onTextChanged: root.query = text
            }
        }
        Grid {
            id: gallery
            width: parent.width
            visible: root.filtered.length > 0
            columns: Math.max(2, Math.min(5, Math.floor(width / 150)))
            columnSpacing: Design.Metrics.gapLoose
            rowSpacing: Design.Metrics.gapLoose
            Repeater {
                model: root.filtered
                T.AbstractButton {
                    id: tile
                    required property var modelData
                    readonly property bool chosen: (root.assignment.path || "") === modelData.path
                    width: Math.floor((gallery.width - (gallery.columns - 1) * gallery.columnSpacing) / gallery.columns)
                    height: picture.height + Design.Metrics.space6 + label.height
                    Accessible.name: modelData.name
                    Accessible.selected: chosen
                    Accessible.description: chosen ? qsTr("Selected") : ""
                    onClicked: root.choose(modelData.path, "")
                    contentItem: Item {
                        LookImage {
                            id: picture
                            width: parent.width
                            height: Math.round(width * 9 / 16)
                            radius: Design.Metrics.radiusControl
                            path: tile.modelData.path
                            fallback: root.fallbackWallpaper
                            decodeWidth: 360
                        }
                        // The state border stays, and the keyboard focus is the ring outside it.
                        Rectangle {
                            anchors.fill: picture
                            radius: picture.radius
                            color: "transparent"
                            border.width: tile.chosen ? Design.Metrics.focusWidth : Design.Metrics.lineWidth
                            border.color: tile.chosen ? Design.Theme.accent : tile.hovered ? Design.Theme.muted : Design.Theme.line
                            Design.FocusRing {
                                target: tile
                                around: parent.radius
                            }
                        }
                        LookText {
                            id: label
                            anchors.top: picture.bottom
                            anchors.topMargin: Design.Metrics.space6
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: tile.modelData.name
                            size: Design.Metrics.textLabel
                            muted: !tile.chosen
                            wrapMode: Text.NoWrap
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
        Design.EmptyState {
            width: parent.width
            visible: root.filtered.length === 0
            iconName: "image"
            text: root.query === "" ? qsTr("No pictures here") : qsTr("No matching wallpapers")
            Design.PushButton {
                text: qsTr("Show all wallpapers")
                onClicked: {
                    search.clear();
                    root.filter = "All";
                }
            }
        }
    }

    Design.SettingGroup {
        width: parent.width
        Design.SettingRow {
            text: qsTr("A picture from a file")
            Design.PushButton {
                enabled: !AppearanceLibrary.busy
                text: qsTr("Select")
                Accessible.name: qsTr("Select a picture from a file")
                onClicked: root.imagesRequested()
            }
        }
        LookChoice {
            text: qsTr("Position")
            enabled: !!root.assignment.path
            options: [
                {
                    value: "fill",
                    text: qsTr("Fill")
                },
                {
                    value: "fit",
                    text: qsTr("Fit")
                },
                {
                    value: "stretch",
                    text: qsTr("Stretch")
                },
                {
                    value: "center",
                    text: qsTr("Center")
                }
            ]
            value: root.assignment.fit || "fill"
            onPicked: fit => root.choose(root.assignment.path, fit)
        }
        LookToggle {
            visible: root.several
            text: qsTr("The same picture on each screen")
            checked: root.controller.linked
            onToggled: linked => {
                root.controller.linked = linked;
                if (linked)
                    root.choose(root.assignment.path || "", "");
            }
        }
        Design.SettingRow {
            text: qsTr("Colors from the picture")
            Row {
                spacing: Design.Metrics.gapLoose
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Design.Metrics.space4
                    Repeater {
                        objectName: "wallpaperColors"
                        model: root.colors
                        Rectangle {
                            required property color modelData
                            width: 16
                            height: 16
                            radius: Design.Metrics.radiusInner
                            color: modelData
                        }
                    }
                }
                Style.Switch {
                    checked: Appearance.settings.palette === "wallpaper"
                    Accessible.name: qsTr("Colors from the picture")
                    onToggled: {
                        const on = checked;
                        checked = Qt.binding(() => Appearance.settings.palette === "wallpaper");
                        AppearanceStore.setValue("palette", on ? "wallpaper" : "spectrum");
                        if (on && root.assignment.path)
                            root.choose(root.assignment.path, "");
                    }
                }
            }
        }
    }
}
