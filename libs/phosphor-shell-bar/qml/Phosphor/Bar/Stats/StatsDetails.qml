// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Style as Style
import Phosphor.Shell
import Phosphor.Theme

// The details of one resource, in its row: its history if it does not fill, one
// meter for each of its parts, and its other values. A value that the computer does not report
// has no line.
Column {
    id: root

    required property string metric
    property color tint: Design.Theme.accent
    property int minutes: 1
    signal rangeSelected(int value)
    signal networkSettingsRequested
    signal customizeRequested

    readonly property bool online: metric !== "network" || !!StatsModel.network.connected
    // Each entry has a name and a value. An entry with no value is not shown.
    readonly property var facts: {
        const s = StatsModel;
        const sum = (used, total) => s.number(total) > 0 ? qsTr("%1 of %2").arg(s.bytes(used)).arg(s.bytes(total)) : "";
        const share = value => s.number(value) < 0 ? "" : s.percent(value);
        const speed = value => s.number(value) < 0 ? "" : s.rate(value);
        const amount = value => s.number(value) < 0 ? "" : s.bytes(value);
        const clock = value => s.number(value) < 0 ? "" : s.fixed(value / 1000, 2) + " GHz";
        const heat = value => s.number(value) < 0 ? "" : s.fixed(value, 0) + " °C";
        const power = value => s.number(value) < 0 ? "" : s.fixed(value, 1) + " W";
        let list = [];
        switch (root.metric) {
        case "cpu":
            list = [[qsTr("Clock"), clock(s.cpu.clock)], [qsTr("Temperature"), heat(s.cpu.temperature)], [qsTr("Power"), power(s.cpu.power)], [qsTr("Uptime"), s.uptime === "—" ? "" : s.uptime]];
            break;
        case "gpu":
            list = [[qsTr("Video memory"), sum(s.gpu.memoryUsed, s.gpu.memoryTotal)], [qsTr("Temperature"), heat(s.gpu.temperature)], [qsTr("Clock"), clock(s.gpu.clock)], [qsTr("Power"), power(s.gpu.power)], [qsTr("Video encode"), share(s.gpu.encode)], [qsTr("Video decode"), share(s.gpu.decode)]];
            break;
        case "memory":
            list = [[qsTr("Total"), amount(s.memory.total)], [qsTr("Swap"), sum(s.memory.swapUsed, s.memory.swapTotal)], [qsTr("Available"), amount(s.memory.available)]];
            break;
        case "network":
            if (root.online)
                list = [[qsTr("Download"), speed(s.network.down)], [qsTr("Upload"), speed(s.network.up)], [qsTr("Address"), s.network.address || ""], [qsTr("Link"), s.number(s.network.speed) <= 0 ? "" : s.network.speed >= 1000 ? qsTr("%1 Gbit/s").arg(s.fixed(s.network.speed / 1000, 1)) : qsTr("%1 Mbit/s").arg(s.fixed(s.network.speed, 0))], [qsTr("Received"), amount(s.network.received)], [qsTr("Sent"), amount(s.network.sent)]];
            break;
        case "storage":
            list = [[qsTr("Read"), speed(s.storage.read)], [qsTr("Write"), speed(s.storage.write)]];
            break;
        }
        return list.filter(entry => entry[1] !== "");
    }

    width: parent ? parent.width : 0
    spacing: Design.Metrics.gap

    // The buttons of the readings: beside the range, or alone.
    Component {
        id: actions

        Row {
            spacing: Design.Metrics.space4

            Design.IconButton {
                objectName: "statsNetworkSettings"
                visible: root.metric === "network"
                iconName: "network"
                text: qsTr("Network settings")
                onClicked: root.networkSettingsRequested()
            }
            Design.IconButton {
                objectName: "statsPause"
                iconName: SystemStats.paused ? "play" : "pause"
                text: SystemStats.paused ? qsTr("Resume live readings") : qsTr("Pause live readings")
                onClicked: SystemStats.paused = !SystemStats.paused
            }
            Design.IconButton {
                objectName: "statsCustomize"
                iconName: "tune"
                text: qsTr("Settings of the readings in the bar")
                onClicked: root.customizeRequested()
            }
        }
    }

    StatsChart {
        id: history

        objectName: "statsHistory"
        width: parent.width
        height: 48
        visible: root.metric !== "memory" && root.metric !== "storage" && root.online
        metric: root.metric === "gpu" ? StatsModel.gpuMetric : root.metric
        minutes: root.minutes
        // A network has no upper limit, so its highest value is near the top.
        maximum: root.metric === "network" ? history.samples.reduce((peak, sample) => Math.max(peak, sample.value * 1.15), 1000) : 100
        tint: root.tint
        grid: false
    }

    Item {
        width: parent.width
        height: Design.Metrics.controlHeight
        visible: history.visible

        Design.Segmented {
            id: range

            objectName: "statsRange"
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("History")
            Accessible.description: options.find(option => option.value === root.minutes)?.text ?? ""
            options: [1, 5, 15].map(value => ({
                        value: value,
                        text: qsTr("%1 min").arg(value)
                    }))
            value: root.minutes
            onPicked: value => {
                root.rangeSelected(value);
                // The control wrote its own value. The panel keeps it.
                range.value = Qt.binding(() => root.minutes);
            }
        }

        Loader {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            active: history.visible
            sourceComponent: actions
        }
    }

    // One meter for each thread of the processor. A meter of many threads is
    // too short to show a low load, so those are one row of bars that stand.
    Grid {
        id: threads

        readonly property var list: root.metric === "cpu" ? StatsModel.cpu.threads || [] : []
        readonly property bool bars: list.length > 8
        // More than 32 bars in a row are too thin, so there are more rows.
        readonly property int barRows: Math.ceil(list.length / 32)

        objectName: "statsThreads"
        width: parent.width
        columns: Math.max(1, bars ? Math.ceil(list.length / barRows) : Math.min(4, list.length))
        spacing: !bars ? Design.Metrics.space8 : columns > 16 ? Design.Metrics.space2 : Design.Metrics.space4
        visible: list.length > 0

        Repeater {
            model: threads.list.length

            Item {
                id: cell

                required property int index
                readonly property var thread: threads.list[index]
                readonly property real load: Math.min(1, Math.max(0, StatsModel.number(thread?.usage) / 100))
                readonly property color color: StatsModel.isUsageAlert(StatsModel.number(thread?.usage)) ? Design.Theme.danger : Design.Theme.accent

                width: (threads.width - (threads.columns - 1) * threads.spacing) / threads.columns
                height: threads.bars ? Design.Metrics.space32 : meter.implicitHeight
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Thread %1, %2").arg((thread?.id ?? index) + 1).arg(StatsModel.percent(thread?.usage))

                Design.Meter {
                    id: meter

                    visible: !threads.bars
                    width: parent.width
                    value: cell.load
                    color: cell.color
                }
                Rectangle {
                    visible: threads.bars
                    anchors.fill: parent
                    radius: Design.Metrics.space2
                    color: Design.Theme.track

                    Rectangle {
                        objectName: "statsThreadLoad"
                        anchors.bottom: parent.bottom
                        width: parent.width
                        // The lowest load is a line that you can see.
                        height: Math.max(Design.Metrics.space2, cell.load * parent.height)
                        radius: Math.min(parent.radius, height / 2)
                        color: cell.color
                        visible: cell.load > 0

                        Behavior on height {
                            Design.FlowSpring {}
                        }
                        Behavior on color {
                            Design.Tint {}
                        }
                    }
                }
            }
        }
    }

    // The memory and the swap, side by side.
    Row {
        id: parts

        readonly property var list: {
            const memory = StatsModel.memory;
            return root.metric !== "memory" ? [] : [[memory.used, memory.total], [memory.swapUsed, memory.swapTotal]].filter(part => StatsModel.number(part[1]) > 0);
        }

        width: parent.width
        spacing: Design.Metrics.space8
        visible: list.length > 0

        Repeater {
            model: parts.list.length

            Design.Meter {
                required property int index
                readonly property var part: parts.list[index] ?? [0, 1]

                objectName: "statsPart" + index
                width: (parts.width - (parts.list.length - 1) * parts.spacing) / Math.max(1, parts.list.length)
                value: Math.max(0, StatsModel.number(part[0])) / part[1]
                color: index === 0 ? root.tint : Design.Theme.accent
            }
        }
    }

    Style.ComboBox {
        objectName: "statsGpu"
        font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
        width: parent.width
        visible: root.metric === "gpu" && StatsModel.gpus.length > 1
        model: root.metric === "gpu" ? StatsModel.gpus : []
        textRole: "name"
        valueRole: "id"
        currentIndex: Math.max(0, StatsModel.gpus.findIndex(gpu => gpu.id === StatsModel.gpu.id))
        Accessible.name: qsTr("Graphics card")
        onActivated: AppearanceStore.setValue("statsGpuId", currentValue)
    }

    // One meter for each drive, with the space that is left.
    Repeater {
        model: root.metric === "storage" ? StatsModel.drives.length : 0

        Column {
            id: drive

            required property int index
            readonly property var entry: StatsModel.drives[index] ?? ({})
            readonly property bool low: StatsModel.isUsageAlert(StatsModel.number(entry.usage))

            objectName: "statsDrive" + index
            width: root.width
            spacing: Design.Metrics.space4

            PanelFact {
                Accessible.description: [drive.low ? qsTr("Low space") : "", drive.entry.mount || ""].filter(part => part !== "").join(". ")
                label: drive.entry.mount === "/" ? qsTr("System") : drive.entry.mount === "/home" ? qsTr("Home") : drive.entry.name || drive.entry.mount || ""
                value: qsTr("%1 free of %2").arg(StatsModel.bytes(drive.entry.free)).arg(StatsModel.bytes(drive.entry.total))
            }
            Design.Meter {
                width: parent.width
                value: StatsModel.number(drive.entry.usage) / 100
                color: drive.low ? Design.Theme.danger : Design.Theme.accent
            }
        }
    }

    Column {
        width: parent.width
        spacing: Design.Metrics.gap
        visible: root.facts.length > 0

        Repeater {
            model: root.facts.length

            PanelFact {
                required property int index
                label: root.facts[index]?.[0] ?? ""
                value: root.facts[index]?.[1] ?? ""
            }
        }
    }

    Item {
        width: parent.width
        height: Design.Metrics.controlHeight
        visible: !history.visible

        Loader {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            active: !history.visible
            sourceComponent: actions
        }
    }
}
