// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import "StatusGlyphs.js" as StatusGlyphs
import Phosphor.Widgets

// The settings of the status icons: what the bar shows now, how many icons it
// shows, and the order and the condition of each one.
Column {
    id: root

    required property var controller
    // Where the bell of the bar is, as in ControlCenterButton: the preview shows the same icons.
    property string bell: "shown"
    readonly property var _icons: StatusGlyphs.chipIcons(controller, bell)

    spacing: Design.Metrics.gap

    function focusFirst(reason: int): void {
        limit.forceActiveFocus(reason);
    }
    // `direction` is 0 for the choice, or the step that the user made.
    function focusPolicy(id: string, direction: int, reason: int): void {
        for (let index = 0; index < rows.count; ++index) {
            const row = rows.itemAt(index);
            if (row.key === id) {
                if (direction)
                    row.focusStep(direction, reason);
                else
                    row.focusChoice(reason);
                return;
            }
        }
    }

    Rectangle {
        width: parent.width
        height: Math.max(caption.implicitHeight, preview.height) + 2 * Design.Metrics.space12
        radius: Design.Metrics.radiusCard
        color: Design.Theme.card
        border.width: Design.Metrics.lineWidth
        border.color: Design.Theme.line

        DetailText {
            id: caption

            anchors.left: parent.left
            anchors.leftMargin: Design.Metrics.space12
            anchors.right: preview.left
            anchors.rightMargin: Design.Metrics.space12
            anchors.verticalCenter: parent.verticalCenter
            text: i18n("In the bar")
            font.weight: Design.Metrics.weightStrong
        }
        Rectangle {
            id: preview

            objectName: "statusPreview"
            anchors.right: parent.right
            anchors.rightMargin: Design.Metrics.space12
            anchors.verticalCenter: parent.verticalCenter
            width: icons.implicitWidth + 2 * Design.Metrics.space10
            height: Design.Metrics.controlHeight
            radius: Design.Metrics.radiusControl
            color: Design.Theme.field
            border.width: Design.Metrics.lineWidth
            border.color: Design.Theme.line

            Row {
                id: icons

                anchors.centerIn: parent
                spacing: Design.Metrics.space8

                Repeater {
                    model: root._icons.shown

                    Row {
                        id: shown

                        required property var modelData

                        spacing: Design.Metrics.space4

                        Design.Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: StatusGlyphs.glyph(shown.modelData)
                            size: Design.Metrics.iconSmall
                        }
                        DetailText {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: shown.modelData.id === "battery" && shown.modelData.percent >= 0 && root.controller.showBatteryPercentage
                            text: i18n("%1%").arg(shown.modelData.percent)
                            size: Design.Metrics.textCaption
                            font.family: Design.Metrics.fontMono
                        }
                    }
                }
                Design.Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: root._icons.overflow.length > 0
                    name: "more"
                    size: Design.Metrics.iconSmall
                    color: Design.Theme.muted
                }
            }
        }
    }

    PanelMessage {
        objectName: "statusSettingsError"
        kind: "error"
        text: root.controller ? root.controller.error || "" : ""
    }

    // No column around the two rows: a row draws no line when it is the first of its column.
    Design.SettingRow {
        objectName: "statusVisibleIcons"
        text: i18n("Visible icons")

        Design.Segmented {
            id: limit

            objectName: "statusLimit"
            enabled: root.controller !== null
            label: i18n("Most visible status icons")
            Accessible.description: String(value)
            options: [2, 3, 4, 5, 6].map(value => ({
                        value: value,
                        text: String(value)
                    }))
            value: root.controller ? root.controller.maxVisible : 4
            onPicked: value => {
                root.controller.setMaxVisible(value);
                // The control wrote its own value. The controller decides it.
                limit.value = Qt.binding(() => root.controller ? root.controller.maxVisible : 4);
            }
        }
    }
    Design.SettingRow {
        text: i18n("Battery percentage")

        DetailSwitch {
            objectName: "statusBatteryPercentage"
            on: root.controller && root.controller.showBatteryPercentage
            enabled: root.controller !== null
            Accessible.name: i18n("Battery percentage")
            onClicked: root.controller.setShowBatteryPercentage(!on)
        }
    }

    Item {
        width: parent.width
        height: listName.implicitHeight

        DetailText {
            id: listName

            anchors.verticalCenter: parent.verticalCenter
            text: i18n("Indicators")
            font.weight: Design.Metrics.weightStrong
        }
    }
    Column {
        objectName: "statusRows"
        width: parent.width
        spacing: Design.Metrics.space2

        KeyedRepeater {
            id: rows

            entries: root.controller ? root.controller.icons : []

            ArrangeRow {
                id: row

                required property int index
                readonly property var modelData: rows.entryOf(key)
                readonly property var policies: ["always", "auto", "hidden"]

                group: "phosphor-status-icon"
                prefix: "status"
                title: modelData.title
                description: modelData.description
                first: index === 0
                last: index + 1 === rows.count
                closed: true
                choices: [i18n("Always"), modelData.condition, i18n("Hidden")]
                listChoices: [i18n("Always"), i18n("Hidden")].concat((root.controller?.icons ?? []).map(icon => icon.condition))
                choice: policies.indexOf(modelData.visibility)
                onChosen: (index, reason) => {
                    // The focus shows a ring after a choice with a key.
                    Qt.callLater(root.focusPolicy, key, 0, reason);
                    root.controller.setVisibility(key, policies[index]);
                }
                onStepped: (direction, reason) => {
                    Qt.callLater(root.focusPolicy, key, direction, reason);
                    root.controller.moveIcon(key, direction);
                }
                onDropped: source => {
                    Qt.callLater(root.focusPolicy, source, 0, Qt.OtherFocusReason);
                    root.controller.moveBefore(source, key);
                }

                Design.Icon {
                    anchors.centerIn: parent
                    name: StatusGlyphs.glyph(row.modelData)
                    color: row.modelData.visibility === "hidden" ? Design.Theme.muted : Design.Theme.text
                }
            }
        }
    }
}
