// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import Phosphor.Theme
import Phosphor.Design as Design
import Phosphor.Widgets as Widgets

Grid {
    id: root
    required property var controller
    signal dialogRequested(string mode, var preset)
    signal exportRequested(string id)
    columns: width < 480 ? 1 : 2
    spacing: Design.Metrics.gapLoose

    // A look of the user can bring wallpapers and the bar, so a dialog asks for them. A look of the
    // shell has the style and the edge of the bar only.
    function apply(preset: var): void {
        if (preset.builtIn)
            AppearanceStore.applyPreset(preset.id);
        else
            root.dialogRequested("preset", preset);
    }
    // The settings that a look applies. Only a look that uses its saved palette sets the one of the user.
    function _applied(look: var): var {
        const applied = {};
        for (const key of Object.keys(look)) {
            if (look.palette === "library" || !key.startsWith("libraryPalette"))
                applied[key] = look[key];
        }
        return applied;
    }
    // The settings of a saved look are all in use.
    function _inUse(look: var): bool {
        return Object.keys(look).every(key => JSON.stringify(look[key]) === JSON.stringify(Appearance.settings[key]));
    }

    Widgets.KeyedRepeater {
        id: cards
        entries: AppearanceLibrary.presets
        Rectangle {
            id: card
            required property string key
            readonly property var modelData: cards.entryOf(key)
            readonly property Item control: applyButton.enabled ? applyButton : exportButton
            readonly property var look: root._applied(modelData.settings)
            readonly property bool chosen: modelData.builtIn ? AppearanceStore.currentPreset === modelData.id : root._inUse(look)
            readonly property var colors: {
                // The colors of the wallpaper palette follow the settings.
                Appearance.settings;
                return AppearanceStore.paletteFor(look);
            }
            // A button that is not enabled cannot keep the focus, so the next button has it first.
            function followChosen(): void {
                if (chosen && applyButton.activeFocus)
                    exportButton.forceActiveFocus(applyButton.visualFocus ? Qt.TabFocusReason : Qt.OtherFocusReason);
                else if (chosen && applyButton.focus)
                    exportButton.focus = true;
                applyButton.enabled = !chosen;
            }
            onChosenChanged: followChosen()
            Component.onCompleted: followChosen()
            objectName: "preset-" + modelData.id
            width: (root.width - (root.columns - 1) * root.spacing) / root.columns
            height: body.implicitHeight + 2 * Design.Metrics.padCard
            radius: Design.Metrics.radiusCard
            color: Design.Theme.card
            border.width: chosen ? Design.Metrics.focusWidth : Design.Metrics.lineWidth
            border.color: chosen ? Design.Theme.accent : Design.Theme.line
            Accessible.role: Accessible.Grouping
            Accessible.name: modelData.name

            Column {
                id: body
                x: Design.Metrics.padCard
                y: Design.Metrics.padCard
                width: parent.width - 2 * Design.Metrics.padCard
                spacing: Design.Metrics.space10

                // The desktop with this look: the edge of the bar, the corners and the colors.
                Rectangle {
                    width: parent.width
                    height: 112
                    radius: Design.Metrics.radiusControl
                    color: card.colors.recess
                    border.width: Design.Metrics.lineWidth
                    border.color: Design.Theme.line
                    Rectangle {
                        x: Design.Metrics.space8
                        y: card.look.edge === "bottom" ? parent.height - height - Design.Metrics.space8 : Design.Metrics.space8
                        width: parent.width - 2 * Design.Metrics.space8
                        height: 14
                        radius: Design.Metrics.radiusInner
                        color: Design.Theme.tint(card.colors.stops[1], 0.28)
                    }
                    Row {
                        anchors.centerIn: parent
                        spacing: Design.Metrics.space6
                        Repeater {
                            model: card.colors.stops
                            Rectangle {
                                required property color modelData
                                width: 28
                                height: 28
                                radius: Design.Metrics.radiusInner
                                color: modelData
                            }
                        }
                    }
                }
                Item {
                    width: parent.width
                    height: chips.height
                    LookText {
                        anchors.left: parent.left
                        anchors.right: chips.left
                        anchors.rightMargin: Design.Metrics.space8
                        anchors.verticalCenter: parent.verticalCenter
                        text: card.modelData.name
                        strong: true
                        wrapMode: Text.NoWrap
                        elide: Text.ElideRight
                    }
                    Row {
                        id: chips
                        anchors.right: parent.right
                        spacing: Design.Metrics.space6
                        Design.Chip {
                            text: card.look.material === "solid" ? qsTr("Solid") : qsTr("Glass")
                        }
                        Design.Chip {
                            text: card.look.density === "compact" ? qsTr("Compact") : qsTr("Comfortable")
                        }
                    }
                }
                Row {
                    spacing: Design.Metrics.space8
                    // The edge of the card shows the preset that applies.
                    Design.PushButton {
                        id: applyButton
                        objectName: "apply-" + card.modelData.id
                        text: qsTr("Apply")
                        Accessible.name: card.chosen ? qsTr("%1 is active").arg(card.modelData.name) : qsTr("Apply %1").arg(card.modelData.name)
                        onClicked: root.apply(card.modelData)
                    }
                    Design.PushButton {
                        id: exportButton
                        objectName: "export-" + card.modelData.id
                        flat: true
                        text: qsTr("Export")
                        Accessible.name: qsTr("Export %1").arg(card.modelData.name)
                        onClicked: root.exportRequested(card.modelData.id)
                    }
                    Design.PushButton {
                        objectName: "delete-" + card.modelData.id
                        visible: !card.modelData.builtIn
                        flat: true
                        text: qsTr("Delete")
                        Accessible.name: qsTr("Delete %1").arg(card.modelData.name)
                        onClicked: root.dialogRequested("delete", card.modelData)
                    }
                }
            }
        }
    }
}
