// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Phosphor.Theme
import Phosphor.Design as Design

Column {
    id: root
    property string query: ""
    property string filter: "all"
    readonly property var entries: presets.presets.filter(entry => presets.isCompletePalette(entry.tokens) && (filter === "all" || (filter === "included") === entry.builtIn) && entry.name.toLocaleLowerCase().includes(query.toLocaleLowerCase()))
    spacing: Design.Metrics.gapLoose

    ThemePresets {
        id: presets
        Component.onCompleted: rescan()
    }

    Row {
        width: parent.width
        spacing: Design.Metrics.gap
        LookSegmented {
            id: filterChoice
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Palettes to show")
            options: [
                {
                    value: "all",
                    text: qsTr("All")
                },
                {
                    value: "included",
                    text: qsTr("Included")
                },
                {
                    value: "saved",
                    text: qsTr("Saved")
                }
            ]
            current: root.filter
            onChosen: filter => root.filter = filter
        }
        Design.SearchField {
            id: search
            objectName: "paletteSearch"
            width: Math.max(140, parent.width - filterChoice.width - refresh.width - 2 * parent.spacing)
            placeholderText: qsTr("Search palettes")
            onTextChanged: root.query = text
        }
        Design.IconButton {
            id: refresh
            anchors.verticalCenter: parent.verticalCenter
            iconName: "restart"
            text: qsTr("Read the palettes again")
            onClicked: presets.rescan()
        }
    }

    Grid {
        id: grid
        width: parent.width
        visible: root.entries.length > 0
        columns: width < 520 ? 2 : 3
        spacing: Design.Metrics.gap
        Repeater {
            model: root.entries
            T.AbstractButton {
                id: tile
                required property var modelData
                readonly property bool chosen: Appearance.settings.palette === "library" && Appearance.settings.libraryPaletteName === modelData.name
                width: (grid.width - (grid.columns - 1) * grid.spacing) / grid.columns
                height: 112
                Accessible.name: modelData.name
                Accessible.description: tile.chosen ? qsTr("Active") : state.text
                Accessible.selected: chosen
                onClicked: AppearanceStore.setLibraryPalette(modelData.name, modelData.tokens)
                background: Rectangle {
                    radius: Design.Metrics.radiusCard
                    color: tile.chosen ? Design.Theme.selected : tile.hovered ? Design.Theme.hover : Design.Theme.card
                    border.width: tile.chosen ? Design.Metrics.focusWidth : Design.Metrics.lineWidth
                    border.color: tile.chosen ? Design.Theme.accent : Design.Theme.line
                    Design.FocusRing {
                        target: tile
                        around: parent.radius
                    }
                }
                contentItem: Item {
                    // The surface, a card and the main colors of the palette.
                    Rectangle {
                        id: swatch
                        x: Design.Metrics.space12
                        y: Design.Metrics.space12
                        width: parent.width - 2 * Design.Metrics.space12
                        height: 52
                        radius: Design.Metrics.radiusControl
                        color: tile.modelData.swatches[0]
                        border.width: Design.Metrics.lineWidth
                        border.color: Design.Theme.line
                        Rectangle {
                            x: Design.Metrics.space8
                            y: Design.Metrics.space8
                            width: parent.width - 2 * Design.Metrics.space8
                            height: 14
                            radius: Design.Metrics.radiusInner
                            color: tile.modelData.swatches[1]
                        }
                        Row {
                            id: stops
                            x: Design.Metrics.space8
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: Design.Metrics.space8
                            width: parent.width - 2 * Design.Metrics.space8
                            spacing: Design.Metrics.space4
                            Repeater {
                                id: colors
                                model: tile.modelData.swatches.slice(2).concat(tile.modelData.tokens.error ? [tile.modelData.tokens.error] : [])
                                Rectangle {
                                    required property color modelData
                                    width: (stops.width - (colors.count - 1) * stops.spacing) / colors.count
                                    height: Design.Metrics.space10
                                    radius: Design.Metrics.markerWidth
                                    color: modelData
                                }
                            }
                        }
                    }
                    LookText {
                        anchors.left: swatch.left
                        anchors.right: state.left
                        anchors.rightMargin: Design.Metrics.space8
                        anchors.verticalCenter: state.verticalCenter
                        text: tile.modelData.name
                        strong: true
                        wrapMode: Text.NoWrap
                        elide: Text.ElideRight
                    }
                    Design.Chip {
                        id: state
                        anchors.right: swatch.right
                        anchors.top: swatch.bottom
                        anchors.topMargin: Design.Metrics.space6
                        text: tile.modelData.builtIn ? qsTr("Included") : qsTr("Saved")
                    }
                }
            }
        }
    }

    Design.EmptyState {
        visible: root.entries.length === 0
        width: parent.width
        iconName: "palette"
        text: root.query === "" && root.filter === "saved" ? qsTr("No saved palettes") : qsTr("No matching palettes")
        Design.PushButton {
            text: root.query === "" ? qsTr("Show all palettes") : qsTr("Clear search")
            onClicked: {
                search.clear();
                root.filter = "all";
            }
        }
    }

    // Where a palette of the user goes. There is no other place that tells it.
    LookText {
        width: parent.width
        text: qsTr("Your palettes are JSON files in %1.").arg(presets.directory)
        muted: true
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
    }
}
