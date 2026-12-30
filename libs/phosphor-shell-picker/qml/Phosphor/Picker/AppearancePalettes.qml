// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Templates as T
import Phosphor.Theme
import Phosphor.Design as Design

Column {
    id: root
    property string query: ""
    property string filter: "all"
    // The palette that the shell uses, or an empty string for the palette of the wallpaper.
    readonly property string current: Appearance.settings.palette === "library" ? "saved:" + Appearance.settings.libraryPaletteName : Appearance.settings.palette === "wallpaper" ? "" : Appearance.settings.palette
    // The palettes of the list. A saved palette in use stays in the list when its file is gone.
    readonly property var palettes: {
        const list = presets.presets.filter(entry => entry.builtIn || presets.isCompletePalette(entry.tokens));
        if (current.startsWith("saved:") && !list.some(entry => keyOf(entry) === current))
            list.push({
                name: Appearance.settings.libraryPaletteName,
                id: "",
                tokens: Appearance.settings.libraryPalette,
                swatches: presets.swatchesFor(Appearance.settings.libraryPalette),
                builtIn: false
            });
        // The Ember preset has colors of its own. They are in the list while the shell uses them.
        if (current === "ember")
            list.push({
                name: qsTr("Ember preset"),
                id: "ember",
                tokens: {},
                swatches: presets.includedSwatches("ember"),
                builtIn: true
            });
        return list;
    }
    readonly property var entries: palettes.filter(entry => (filter === "all" || (filter === "included") === entry.builtIn) && entry.name.toLocaleLowerCase().includes(query.toLocaleLowerCase()))
    spacing: Design.Metrics.gapLoose

    function keyOf(entry: var): string {
        return entry.id || "saved:" + entry.name;
    }
    function focusTile(key: string, reason: int): void {
        for (let i = 0; i < tiles.count; ++i) {
            if (keyOf(entries[i]) === key && !tiles.itemAt(i).activeFocus)
                tiles.itemAt(i).forceActiveFocus(reason);
        }
    }
    // Shows where a palette of the user goes.
    function showFolder(): void {
        folder.open();
    }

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
            width: Math.max(140, parent.width - filterChoice.width - parent.spacing)
            placeholderText: qsTr("Search palettes")
            onTextChanged: root.query = text
        }
    }

    Grid {
        id: grid
        width: parent.width
        visible: root.entries.length > 0
        columns: width < 480 ? 2 : 3
        spacing: Design.Metrics.gap
        Repeater {
            id: tiles
            model: root.entries
            T.AbstractButton {
                id: tile
                Keys.forwardTo: Design.HeldKeys
                required property var modelData
                readonly property bool chosen: root.keyOf(modelData) === root.current
                objectName: "palette-" + root.keyOf(modelData)
                width: (grid.width - (grid.columns - 1) * grid.spacing) / grid.columns
                height: 112
                Accessible.name: modelData.name
                Accessible.description: tile.chosen ? qsTr("Active") : state.text
                Accessible.selected: chosen
                onClicked: {
                    // The list can lose the palette that was in use, which makes the tiles again.
                    Qt.callLater(root.focusTile, root.keyOf(modelData), visualFocus ? Qt.TabFocusReason : Qt.MouseFocusReason);
                    if (modelData.id)
                        AppearanceStore.choosePalette(modelData.id);
                    else
                        AppearanceStore.setLibraryPalette(modelData.name, modelData.tokens);
                }
                background: Rectangle {
                    radius: Design.Metrics.radiusCard
                    color: tile.chosen ? Design.Theme.selected : tile.enabled && tile.hovered ? Design.Theme.hover : Design.Theme.card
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
                                model: tile.modelData.swatches.slice(2)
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
        text: root.query === "" && root.filter === "saved" ? qsTr("No saved palettes") : qsTr("No matching palettes.")
        Design.PushButton {
            text: root.query === "" ? qsTr("Show all palettes") : qsTr("Clear search")
            onClicked: {
                search.clear();
                root.filter = "all";
            }
        }
    }

    Basic.Popup {
        id: folder
        objectName: "paletteFolder"
        x: parent.width - width
        width: Math.min(380, parent.width)
        padding: Design.Metrics.padCard
        focus: true
        background: Design.Surface {}
        contentItem: Column {
            spacing: Design.Metrics.gapLoose
            LookText {
                width: parent.width
                text: qsTr("Your palettes are JSON files in this folder:")
            }
            TextEdit {
                id: path
                objectName: "paletteFolderPath"
                width: parent.width
                text: presets.directory
                readOnly: true
                selectByMouse: true
                activeFocusOnTab: true
                color: Design.Theme.muted
                selectionColor: Design.Theme.tint(Design.Theme.accent, 0.45)
                selectedTextColor: Design.Theme.text
                font.family: Design.Metrics.fontMono
                font.pixelSize: Design.Metrics.textLabel
                font.weight: Design.Metrics.weightBody
                wrapMode: TextEdit.WrapAnywhere
                Accessible.name: qsTr("Folder of the palettes")
                T.ContextMenu.onRequested: position => pathMenu.open(position)
                Design.FieldMenu {
                    id: pathMenu
                    editor: path
                }
            }
            Row {
                spacing: Design.Metrics.gap
                Design.PushButton {
                    text: qsTr("Copy the path")
                    focus: true
                    onClicked: {
                        path.selectAll();
                        path.copy();
                    }
                }
                Design.PushButton {
                    text: qsTr("Read the folder again")
                    onClicked: {
                        presets.rescan();
                        folder.close();
                    }
                }
            }
        }
    }
}
