// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma Singleton
import QtQuick
import Phosphor.Shell
import Phosphor.Theme

QtObject {
    property var snapshot: SystemStats.snapshot
    readonly property var cpu: snapshot.cpu || ({})
    readonly property var memory: snapshot.memory || ({})
    readonly property var network: snapshot.network || ({})
    readonly property var storage: snapshot.storage || ({})
    readonly property var gpus: snapshot.gpus || []
    readonly property var gpu: gpus.find(g => g.id === Appearance.settings.statsGpuId) || gpus[0] || ({})
    readonly property string gpuMetric: "gpu:" + (gpu.id || "")
    readonly property var drives: storage.drives || []
    readonly property var systemDrive: drives.find(d => d.mount === "/") || ({})
    // The drive that the row of the panel shows.
    readonly property var mainDrive: systemDrive.mount ? systemDrive : drives[0] || ({})
    readonly property var metrics: Appearance.settings.statsMetrics
    readonly property string style: Appearance.settings.statsStyle
    property Binding intervalBinding: Binding {
        target: SystemStats
        property: "interval"
        value: Appearance.settings.statsInterval * 1000
    }
    function number(value): real {
        return typeof value === "number" && isFinite(value) ? value : -1;
    }
    function percent(value): string {
        return number(value) < 0 ? "—" : Math.round(value) + "%";
    }
    function fixed(value, decimals: int): string {
        return number(value) < 0 ? "—" : Number(value).toLocaleString(Qt.locale(), "f", decimals);
    }
    function gib(value): string {
        return number(value) < 0 ? "—" : fixed(value / 1073741824, 1);
    }
    function bytes(value): string {
        if (number(value) < 0)
            return "—";
        if (value >= 1099511627776)
            return qsTr("%1 TiB").arg(fixed(value / 1099511627776, 2));
        if (value >= 1073741824)
            return qsTr("%1 GiB").arg(value >= 107374182400 ? fixed(value / 1073741824, 0) : gib(value));
        if (value >= 1048576)
            return qsTr("%1 MiB").arg(fixed(value / 1048576, 1));
        return qsTr("%1 KiB").arg(fixed(value / 1024, 1));
    }
    function rateParts(value) {
        const scale = value >= 1000000000 ? 1000000000 : value >= 1000000 ? 1000000 : value >= 1000 ? 1000 : 1;
        return {
            value: fixed(number(value) < 0 ? -1 : value / scale, scale === 1 ? 0 : 1),
            unit: scale === 1000000000 ? qsTr("GB/s") : scale === 1000000 ? qsTr("MB/s") : scale === 1000 ? qsTr("kB/s") : qsTr("B/s")
        };
    }
    function rate(value): string {
        const parts = rateParts(value);
        return number(value) < 0 ? "—" : qsTr("%1 %2").arg(parts.value).arg(parts.unit);
    }
    function value(metric: string): real {
        return number(metric === "cpu" ? cpu.usage : metric === "gpu" ? gpu.usage : metric === "memory" ? memory.usage : metric === "network" ? network.down : systemDrive.usage);
    }
    function reading(metric: string): string {
        if (metric === "memory" && Appearance.settings.statsMemoryUnit === "used")
            return number(memory.used) < 0 ? "—" : gib(memory.used) + "G";
        if (metric !== "network")
            return percent(value(metric));
        const down = number(network.down);
        if (!network.connected)
            return qsTr("Off");
        if (down < 0)
            return "—";
        return down >= 1000000000 ? fixed(down / 1000000000, 1) + "G" : down >= 1000000 ? fixed(down / 1000000, down >= 10000000 ? 0 : 1) + "M" : down >= 1000 ? fixed(down / 1000, 0) + "k" : fixed(down, 0);
    }
    function label(metric: string): string {
        switch (metric) {
        case "cpu":
            return qsTr("Processor");
        case "gpu":
            return qsTr("Graphics");
        case "memory":
            return qsTr("Memory");
        case "network":
            return qsTr("Network");
        case "storage":
            return qsTr("Storage");
        default:
            return "";
        }
    }
    function shortLabel(metric: string): string {
        switch (metric) {
        case "cpu":
            return "CPU";
        case "gpu":
            return "GPU";
        case "memory":
            return "RAM";
        case "network":
            return "NET";
        case "storage":
            return qsTr("DISK");
        default:
            return "";
        }
    }
    // The icon of the set, for the chip in the bar.
    function chipIcon(metric: string): string {
        switch (metric) {
        case "gpu":
            return "gpu";
        case "memory":
            return "memory";
        case "network":
            return "network";
        case "storage":
            return "disk";
        default:
            return "chip";
        }
    }
    // The name of a row of the panel.
    function rowLabel(metric: string): string {
        return metric === "cpu" ? qsTr("CPU") : metric === "gpu" ? qsTr("GPU") : label(metric);
    }
    // The value of a row of the panel. Memory and storage show the used amount.
    function rowReading(metric: string): string {
        if (metric === "memory")
            return bytes(memory.used);
        if (metric === "storage")
            return bytes(mainDrive.used);
        if (metric === "network")
            return network.connected ? rate(network.down) : qsTr("Off");
        return percent(value(metric));
    }
    // The device behind a resource: the model of a processor or a card, or the
    // network interface.
    function device(metric: string): string {
        switch (metric) {
        case "cpu":
            return [cpu.name || "", number(cpu.cores) === 1 ? qsTr("1 core") : number(cpu.cores) > 0 ? qsTr("%n cores", "", number(cpu.cores)) : ""].filter(part => part !== "").join(", ");
        case "memory":
            return number(memory.cached) < 0 || number(memory.free) < 0 ? "" : qsTr("%1 free, %2 reclaimable").arg(bytes(memory.free)).arg(bytes(memory.cached));
        case "gpu":
            return gpu.name || "";
        case "network":
            return !network.connected ? "" : (network.wireless ? qsTr("Wi-Fi, %1") : qsTr("Ethernet, %1")).arg(network.interface || "");
        default:
            return "";
        }
    }
    // A graphics card or a drive that the computer does not report has no row.
    // Each resource has a row until the first reading, so that the panel does
    // not change its height when it opens.
    function hasReading(metric: string): bool {
        if (snapshot.uptime === undefined)
            return true;
        if (metric === "gpu")
            return [gpu.usage, gpu.memoryTotal, gpu.temperature].some(value => number(value) >= 0);
        return metric !== "storage" || drives.length > 0;
    }
    function tone(metric: string): int {
        switch (metric) {
        case "gpu":
            return 2;
        case "memory":
            return 1;
        case "storage":
            return 3;
        default:
            return 0;
        }
    }
    readonly property real highUsageThreshold: 90
    readonly property real highTempThreshold: 85
    function isUsageAlert(usage: real): bool {
        const n = number(usage);
        return n >= highUsageThreshold;
    }
    function isTempAlert(temp: real): bool {
        const n = number(temp);
        return n >= highTempThreshold;
    }
    function isAlert(metric: string): bool {
        switch (metric) {
        case "cpu":
            return isUsageAlert(number(cpu.usage)) || isTempAlert(number(cpu.temperature));
        case "gpu":
            return isUsageAlert(number(gpu.usage)) || isTempAlert(number(gpu.temperature));
        case "memory":
            return isUsageAlert(number(memory.usage));
        case "storage":
            return drives.some(d => isUsageAlert(number(d.usage)));
        default:
            return false;
        }
    }
    readonly property string uptime: {
        const seconds = number(snapshot.uptime);
        if (seconds < 0)
            return "—";
        const hours = Math.floor(seconds / 3600), minutes = Math.floor(seconds % 3600 / 60);
        return hours >= 24 ? qsTr("%1d %2h").arg(Math.floor(hours / 24)).arg(hours % 24) : qsTr("%1h %2m").arg(hours).arg(minutes);
    }
}
