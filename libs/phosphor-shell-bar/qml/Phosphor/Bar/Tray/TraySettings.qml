// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

// The settings of the tray: which apps show in the bar, and in which order.
QuickDetailFrame {
    id: root

    objectName: "traySettingsPage"
    embedded: true
    title: qsTr("Tray")

    readonly property var filtered: TrayModel.items.filter(entry => TrayModel.title(entry).toLocaleLowerCase().includes(search.text.trim().toLocaleLowerCase()))

    // Gives the focus to the row of an app after a choice or a move.
    // `direction` is 0 for the choice, or the step that the user made.
    function focusApp(key: string, direction: int, reason: int): void {
        for (let i = 0; i < rows.count; ++i) {
            const row = rows.itemAt(i);
            if (row?.key === key) {
                if (direction)
                    row.focusStep(direction, reason);
                else
                    row.focusChoice(reason);
                return;
            }
        }
    }

    Column {
        width: parent.width

        Design.SettingRow {
            text: qsTr("Icon color")

            Design.Segmented {
                id: icons

                objectName: "trayIconStyle"
                label: qsTr("Icon color")
                Accessible.description: options.find(option => option.value === Appearance.settings.trayIcons)?.text ?? ""
                options: [
                    {
                        value: "symbolic",
                        text: qsTr("Theme")
                    },
                    {
                        value: "color",
                        text: qsTr("App")
                    }
                ]
                value: Appearance.settings.trayIcons
                onPicked: value => {
                    AppearanceStore.setValue("trayIcons", value);
                    icons.value = Qt.binding(() => Appearance.settings.trayIcons);
                }
            }
        }
        Design.SettingRow {
            text: qsTr("Icons in the bar")

            Design.Segmented {
                id: limit

                objectName: "trayLimit"
                label: qsTr("Most icons in the bar")
                Accessible.description: String(Appearance.settings.trayLimit)
                options: [0, 1, 2, 3, 4].map(value => ({
                            value: value,
                            text: String(value)
                        }))
                value: Appearance.settings.trayLimit
                onPicked: value => {
                    AppearanceStore.setValue("trayLimit", value);
                    limit.value = Qt.binding(() => Appearance.settings.trayLimit);
                }
            }
        }
        Design.SettingRow {
            text: qsTr("Show apps that need you")

            DetailSwitch {
                objectName: "trayAttention"
                on: Appearance.settings.trayAttention
                Accessible.name: qsTr("Show apps that need you")
                onClicked: AppearanceStore.setValue("trayAttention", !on)
            }
        }
    }
    // The limit is a maximum: an automatic app does not fill the bar.
    DetailText {
        objectName: "trayLimitNote"
        width: parent.width
        text: Appearance.settings.trayLimit === 0 ? qsTr("No app shows in the bar.") : Appearance.settings.trayAttention ? qsTr("This is a maximum. Pinned and automatic apps that need you come first, then the other pinned apps.") : qsTr("This is a maximum. Only pinned apps show in the bar.")
        muted: true
        size: Design.Metrics.textLabel
    }
    Design.SearchField {
        id: search

        objectName: "traySearch"
        width: parent.width
        visible: TrayModel.items.length > 8 || text !== ""
        placeholderText: qsTr("Find an app")
        Accessible.name: placeholderText
    }
    Column {
        width: parent.width

        KeyedRepeater {
            id: rows

            entries: root.filtered
            // The preference key can change with the title, and two apps can have the same one.
            keyOf: entry => entry.instanceKey

            ArrangeRow {
                id: row

                readonly property var modelData: rows.entryOf(key)
                readonly property int position: TrayModel.items.findIndex(entry => entry.instanceKey === modelData.instanceKey)
                readonly property var policies: ["pinned", "auto", "overflow", "hidden"]

                group: "phosphor-tray-app"
                prefix: "tray"
                label: modelData.preferenceKey
                title: TrayModel.title(modelData)
                first: position <= 0
                last: position === TrayModel.items.length - 1
                choices: [qsTr("In the bar"), qsTr("Automatic"), qsTr("In overflow"), qsTr("Hidden")]
                choice: policies.indexOf(modelData.visibility)
                onChosen: (index, reason) => {
                    // The focus shows a ring after a choice with a key.
                    Qt.callLater(root.focusApp, key, 0, reason);
                    TrayModel.setVisibility(modelData.preferenceKey, policies[index]);
                }
                onStepped: (direction, reason) => {
                    // At the end of the list, the button is not enabled.
                    Qt.callLater(root.focusApp, key, direction, reason);
                    TrayModel.step(modelData.preferenceKey, direction);
                }
                onDropped: source => {
                    const app = rows.entryOf(source);
                    if (app)
                        TrayModel.move(app.preferenceKey, modelData.preferenceKey);
                }

                TrayIcon {
                    anchors.fill: parent
                    entry: row.modelData
                    tint: Design.Theme.text
                }
            }
        }
    }
    PanelDim {
        visible: TrayModel.items.length === 0
        icon: "tray"
        text: qsTr("No background apps")
    }
    DetailText {
        width: parent.width
        visible: TrayModel.items.length > 0 && root.filtered.length === 0
        text: qsTr("No app has this name.")
        muted: true
        size: Design.Metrics.textLabel
    }
    Design.PushButton {
        objectName: "trayReset"
        text: qsTr("Reset")
        onClicked: TrayModel.reset()
    }
}
