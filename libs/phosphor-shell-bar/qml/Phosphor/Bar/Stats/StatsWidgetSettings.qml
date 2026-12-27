// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

// The settings of the readings in the bar.
QuickDetailFrame {
    id: root

    title: qsTr("Readings in the bar")

    property int interval: Appearance.settings.statsInterval
    // The settings file can have a different number of seconds. It stays a
    // choice while the page is open, so that no choice moves under the pointer.
    property int otherInterval: 0
    readonly property var intervals: (otherInterval > 0 ? [1, 2, 5, otherInterval] : [1, 2, 5]).sort((a, b) => a - b)

    function keepInterval(): void {
        if (![1, 2, 5].includes(root.interval))
            root.otherInterval = root.interval;
    }
    onIntervalChanged: root.keepInterval()
    Component.onCompleted: root.keepInterval()

    function toggle(metric: string): void {
        const selected = StatsModel.metrics.slice();
        const index = selected.indexOf(metric);
        if (index >= 0 && selected.length > 1)
            selected.splice(index, 1);
        else if (index < 0 && selected.length < 3)
            selected.push(metric);
        AppearanceStore.setValue("statsMetrics", selected);
    }

    // One choice of a setting. The store decides the value.
    component Choice: Design.SettingRow {
        id: choice

        required property string key
        required property var current
        property alias options: control.options

        Design.Segmented {
            id: control

            objectName: choice.key
            label: choice.text
            Accessible.description: options.find(option => option.value === choice.current)?.text ?? ""
            value: choice.current
            onPicked: value => {
                AppearanceStore.setValue(choice.key, value);
                control.value = Qt.binding(() => choice.current);
            }
        }
    }

    PanelMessage {
        kind: "error"
        text: AppearanceStore.error
    }

    Column {
        width: parent.width

        Repeater {
            model: ["cpu", "gpu", "memory", "network", "storage"]

            PanelRow {
                required property string modelData

                objectName: "statsMetric_" + modelData
                icon: StatsModel.chipIcon(modelData)
                text: StatsModel.rowLabel(modelData)
                checkable: true
                selected: StatsModel.metrics.includes(modelData)
                // The bar shows one reading at least and three at most.
                enabled: selected ? StatsModel.metrics.length > 1 : StatsModel.metrics.length < 3
                opacity: enabled || selected ? 1 : Design.Theme.disabled
                description: enabled ? "" : selected ? qsTr("The bar shows one reading at least.") : qsTr("The bar shows three readings at most.")
                onClicked: root.toggle(modelData)
            }
        }
    }

    Column {
        width: parent.width

        Choice {
            text: qsTr("Style")
            key: "statsStyle"
            current: Appearance.settings.statsStyle
            options: [
                {
                    value: "numbers",
                    text: qsTr("Numbers")
                },
                {
                    value: "meters",
                    text: qsTr("Meters")
                },
                {
                    value: "traces",
                    text: qsTr("Traces")
                }
            ]
        }
        Choice {
            text: qsTr("Memory")
            key: "statsMemoryUnit"
            current: Appearance.settings.statsMemoryUnit
            options: [
                {
                    value: "percent",
                    text: qsTr("Percent")
                },
                {
                    value: "used",
                    text: qsTr("Used GiB")
                }
            ]
        }
        Choice {
            text: qsTr("Refresh every")
            key: "statsInterval"
            current: root.interval
            options: root.intervals.map(value => ({
                        value: value,
                        text: qsTr("%1 s").arg(value)
                    }))
        }
    }

    Design.PushButton {
        objectName: "statsReset"
        text: qsTr("Reset")
        onClicked: {
            const next = Object.assign({}, Appearance.settings, {
                statsStyle: "numbers",
                statsMetrics: ["cpu"],
                statsMemoryUnit: "percent",
                statsInterval: 2,
                statsGpuId: ""
            });
            AppearanceStore.setValues(next);
        }
    }
}
