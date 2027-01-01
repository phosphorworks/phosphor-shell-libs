// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Design as Design
import Phosphor.Shell
import Phosphor.Theme
import "../../../tests/qml/FocusChecks.js" as FocusChecks

TestCase {
    id: testCase

    name: "Stats"
    visible: true
    when: windowShown

    Component {
        id: chartComp
        StatsChart {
            width: 120
            height: 40
            metric: "memory"
            visible: false
        }
    }

    Component {
        id: panelComp
        StatsPanel {
            width: implicitWidth
            height: implicitHeight
            property int closes: 0
            property int networkRequests: 0
            onCloseRequested: closes++
            onNetworkSettingsRequested: networkRequests++
        }
    }

    Component {
        id: spyComp
        SignalSpy {}
    }

    property var savedSettings: ({})
    function initTestCase() {
        savedSettings = JSON.parse(JSON.stringify(AppearanceStore.values));
    }
    function cleanup() {
        pluralForms.drop();
        AppearanceStore.setValues(savedSettings);
        StatsModel.snapshot = Qt.binding(() => SystemStats.snapshot);
        SystemStats.paused = false;
    }

    // The readings of one computer. `parts` replaces some of them.
    function panel(parts) {
        StatsModel.snapshot = Object.assign({
            uptime: 7260,
            cpu: {
                usage: 28,
                temperature: 54,
                clock: 4200,
                power: -1,
                threads: [
                    {
                        id: 0,
                        usage: 42
                    },
                    {
                        id: 1,
                        usage: 95
                    }
                ]
            },
            gpus: [
                {
                    id: "a",
                    name: "Card A",
                    usage: 16,
                    memoryUsed: 3 * 1073741824,
                    memoryTotal: 12 * 1073741824,
                    temperature: 40,
                    clock: -1,
                    power: -1,
                    encode: 5,
                    decode: -1
                }
            ],
            memory: {
                usage: 29,
                used: 18.4 * 1073741824,
                total: 64 * 1073741824,
                available: 45 * 1073741824,
                swapUsed: 1073741824,
                swapTotal: 8 * 1073741824
            },
            network: {
                connected: true,
                down: 12400000,
                up: 800000,
                address: "192.0.2.10",
                speed: 1000
            },
            storage: {
                read: 0,
                write: 2000,
                drives: [
                    {
                        mount: "/",
                        usage: 62,
                        used: 358 * 1073741824,
                        free: 200 * 1073741824,
                        total: 558 * 1073741824
                    },
                    {
                        mount: "/home",
                        usage: 95,
                        used: 95 * 1073741824,
                        free: 5 * 1073741824,
                        total: 100 * 1073741824
                    }
                ]
            }
        }, parts || {});
        const item = createTemporaryObject(panelComp, testCase);
        verify(item !== null);
        waitForRendering(item);
        return item;
    }
    function facts(item) {
        const result = {};
        for (const fact of FocusChecks.itemsUnder(item, node => node.visible && node.label !== undefined && node.value !== undefined && String(node).startsWith("PanelFact")))
            result[fact.label] = fact.value;
        return result;
    }

    // Five rows with a value each, and no title, no text and no button.
    function test_the_panel_is_one_row_for_each_resource() {
        const item = panel();
        const values = ["cpu", "gpu", "memory", "network", "storage"].map(metric => findChild(findChild(item, "statsRow-" + metric), "statsValue").text);
        compare(values, ["28%", "16%", "18.4 GiB", "12.4 MB/s", "358 GiB"]);
        const texts = FocusChecks.itemsUnder(item, node => node.visible && node.font !== undefined && typeof node.text === "string" && node.text !== "" && typeof node.clicked !== "function").map(node => node.text).filter(text => !values.includes(text));
        compare(texts, ["CPU", "GPU", "Memory", "Network", "Storage"]);
        verify(findChild(findChild(item, "statsRow-cpu"), "statsTrace").visible);
        verify(findChild(findChild(item, "statsRow-memory"), "statsLevel").visible);
    }

    // A resource that the computer does not have has no row.
    function test_a_resource_with_no_reading_has_no_row() {
        const item = panel({
            gpus: [],
            storage: {
                drives: []
            },
            network: {
                connected: false
            }
        });
        verify(!findChild(item, "statsRow-gpu").visible);
        verify(!findChild(item, "statsRow-storage").visible);
        verify(findChild(item, "statsRow-memory").visible);
        compare(findChild(findChild(item, "statsRow-network"), "statsValue").text, "Off");
        // The keys go over the rows that are not there.
        findChild(item, "statsRow-cpu").control.forceActiveFocus();
        keyClick(Qt.Key_Down);
        verify(findChild(item, "statsRow-memory").control.activeFocus);
        keyClick(Qt.Key_Up);
        verify(findChild(item, "statsRow-cpu").control.activeFocus);
    }

    // A press opens the row in the same panel, and only one row is open.
    function test_a_row_opens_its_details_in_place() {
        const item = panel();
        const cpu = findChild(item, "statsRow-cpu");
        const closed = item.implicitHeight;
        mouseClick(cpu.control);
        compare(item.page, "cpu");
        tryVerify(() => item.implicitHeight > closed);
        compare(facts(item), {
            "Temperature": "54 °C",
            "Clock": "4.20 GHz",
            "Uptime": "2h 1m"
        });
        const threads = FocusChecks.itemsUnder(findChild(item, "statsThreads"), node => node.thread !== undefined);
        compare(threads.map(node => node.Accessible.name), ["Thread 1, 42%", "Thread 2, 95%"]);
        compare(threads[1].color, Design.Theme.danger);
        const gpu = findChild(item, "statsRow-gpu");
        gpu.control.clicked();
        verify(gpu.open && !cpu.open);
        compare(facts(item)["Video memory"], "3.0 GiB of 12.0 GiB");
        compare(facts(item)["Video encode"], "5%");
        verify(facts(item)["Video decode"] === undefined, "a value that is not reported has no line");
        findChild(item, "statsRow-memory").control.clicked();
        // The memory fills, so it has a meter for each part and no history.
        compare(facts(item), {
            "Total": "64.0 GiB",
            "Swap": "1.0 GiB of 8.0 GiB",
            "Available": "45.0 GiB"
        });
        const details = findChild(item, "statsRow-memory");
        verify(!findChild(details, "statsHistory").visible && !findChild(details, "statsRange").visible);
        const [used, swap] = [findChild(details, "statsPart0"), findChild(details, "statsPart1")];
        fuzzyCompare(used.value, 18.4 / 64, 0.001);
        fuzzyCompare(swap.value, 1 / 8, 0.001);
        verify(used.y === swap.y && used.x + used.width < swap.x);
        verify(findChild(details, "statsPause").visible);
        StatsModel.snapshot = Object.assign({}, StatsModel.snapshot, {
            memory: {
                usage: 29,
                used: 1,
                total: 4,
                swapUsed: 0,
                swapTotal: 0
            }
        });
        compare(findChild(details, "statsPart1"), null, "no swap has no meter");
        findChild(item, "statsRow-storage").control.clicked();
        compare(facts(item)["Home"], "5.0 GiB free of 100 GiB");
        keyClick(Qt.Key_Escape);
        compare(item.closes, 1);
        findChild(item, "statsRow-storage").control.clicked();
        compare(item.page, "overview");
    }

    function test_the_threads_read_well_for_each_processor() {
        for (const [count, columns] of [[4, 4], [8, 4], [16, 16], [24, 24], [32, 32], [64, 32], [96, 32]]) {
            const item = panel({
                cpu: {
                    usage: 5,
                    threads: Array.from({
                        length: count
                    }, (_, id) => ({
                                id,
                                usage: id === 1 ? 50 : 3
                            }))
                }
            });
            findChild(item, "statsRow-cpu").control.clicked();
            const grid = findChild(item, "statsThreads");
            compare(grid.columns, columns, count + " threads");
            const cells = FocusChecks.itemsUnder(grid, node => node.thread !== undefined);
            compare(cells.length, count);
            verify(cells[0].width >= 5, count + " threads");
            verify(cells[count - 1].x + cells[count - 1].width <= grid.width + 0.5, count + " threads");
            if (count > 8) {
                // A bar stands, so a half load is half of its height and a low load is a thin line.
                const half = findChild(cells[1], "statsThreadLoad");
                tryVerify(() => Math.abs(half.height - cells[1].height / 2) < 0.5);
                verify(findChild(cells[0], "statsThreadLoad").height < 4);
            }
            item.destroy();
        }
    }

    // The range, the pause and the network settings are in the open row.
    function test_the_open_row_keeps_the_controls() {
        const item = panel();
        findChild(item, "statsRow-network").control.clicked();
        compare(facts(item)["Address"], "192.0.2.10");
        const range = findChild(item, "statsRange");
        range.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        compare(item.minutes, 5);
        compare(findChild(item, "statsHistory").minutes, 5);
        findChild(item, "statsNetworkSettings").clicked();
        compare(item.networkRequests, 1);
        verify(!findChild(item, "statsPaused").visible);
        findChild(item, "statsPause").clicked();
        verify(SystemStats.paused);
        findChild(item, "statsRow-network").control.clicked();
        // The closed panel shows that its values are old.
        const resume = findChild(item, "statsPaused");
        verify(resume.visible);
        resume.clicked();
        verify(!SystemStats.paused);
    }

    // The settings have the names of their controls and no other text.
    function test_the_settings_of_the_readings() {
        const item = panel();
        AppearanceStore.setValue("statsMetrics", ["cpu", "gpu", "memory"]);
        findChild(item, "statsRow-cpu").control.clicked();
        findChild(item, "statsCustomize").clicked();
        compare(item.page, "customize");
        const network = findChild(item, "statsMetric_network");
        verify(!network.enabled, "three readings at most");
        compare(network.description, "The bar shows three readings at most.");
        findChild(item, "statsMetric_gpu").clicked();
        compare(Array.from(Appearance.settings.statsMetrics), ["cpu", "memory"]);
        verify(network.enabled);
        // The last reading stays. It is disabled, but it is the choice that applies, so it is not dim.
        findChild(item, "statsMetric_cpu").clicked();
        const last = findChild(item, "statsMetric_memory");
        verify(!last.enabled);
        compare(last.opacity * last.control.parent.opacity * last.control.opacity, 1);
        findChild(item, "statsMetric_cpu").clicked();
        compare(Array.from(Appearance.settings.statsMetrics), ["memory", "cpu"]);
        findChild(item, "statsMetric_memory").clicked();
        findChild(item, "statsMetric_memory").clicked();
        compare(Array.from(Appearance.settings.statsMetrics), ["cpu", "memory"]);
        network.clicked();
        compare(Array.from(Appearance.settings.statsMetrics), ["cpu", "memory", "network"]);
        const style = findChild(item, "statsStyle");
        AppearanceStore.setValue("statsStyle", "numbers");
        compare(style.value, "numbers");
        style.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        compare(Appearance.settings.statsStyle, "meters");
        AppearanceStore.setValue("statsStyle", "traces");
        compare(style.value, "traces", "the control follows the store after a choice");
        const unit = findChild(item, "statsMemoryUnit");
        AppearanceStore.setValue("statsMemoryUnit", "percent");
        unit.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        compare(Appearance.settings.statsMemoryUnit, "used");
        const interval = findChild(item, "statsInterval");
        AppearanceStore.setValue("statsInterval", 1);
        interval.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        compare(Appearance.settings.statsInterval, 2);
        findChild(item, "statsReset").clicked();
        compare(Appearance.settings.statsMemoryUnit, "percent");
        keyClick(Qt.Key_Escape);
        compare(item.page, "overview");
        verify(findChild(item, "statsRow-cpu").control.activeFocus);
    }

    Component {
        id: widgetSettingsComponent
        StatsWidgetSettings {}
    }

    // Only a key shows the ring of the focus.
    function test_the_pointer_shows_no_ring() {
        const item = panel({});
        item.open("customize");
        tryVerify(() => !!findChild(item, "detailBack"));
        waitForRendering(item);
        mouseClick(findChild(item, "detailBack"));
        compare(item.page, "overview");
        const row = findChild(item, "statsRow-cpu").control;
        tryCompare(row, "activeFocus", true);
        verify(!row.visualFocus, "a click goes back with no ring");
        item.open("customize");
        tryVerify(() => !!findChild(item, "detailBack"));
        findChild(item, "detailBack").forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        tryVerify(() => row.visualFocus, 5000, "a key goes back with the ring");
        row.clicked();
        tryVerify(() => !!findChild(item, "statsCustomize"));
        findChild(item, "statsCustomize").forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        tryVerify(() => findChild(item, "detailBack")?.visualFocus ?? false, 5000, "a key opens the settings with the ring");
    }
    function test_a_held_key_opens_a_row_one_time() {
        const item = panel({});
        waitForRendering(item);
        const row = findChild(item, "statsRow-cpu").control;
        let presses = 0;
        row.clicked.connect(() => ++presses);
        for (const key of [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space]) {
            presses = 0;
            row.forceActiveFocus(Qt.TabFocusReason);
            heldKey.hold(item, key);
            compare(presses, 1);
        }
    }
    // The settings file can have an interval that is not one of the usual ones.
    function test_the_interval_in_use_is_always_a_choice() {
        const item = createTemporaryObject(widgetSettingsComponent, testCase, {
            interval: 3
        });
        const control = findChild(item, "statsInterval");
        const values = () => control.options.map(option => option.value);
        compare(values(), [1, 2, 3, 5]);
        compare(control.value, 3);
        compare(control.Accessible.description, "3 s");
        item.interval = 10;
        compare(values(), [1, 2, 5, 10]);
        compare(control.value, 10);
        item.interval = 2;
        compare(values(), [1, 2, 5, 10], "no choice moves after a pick");
        compare(control.value, 2);
        const usual = createTemporaryObject(widgetSettingsComponent, testCase, {
            interval: 2
        });
        compare(findChild(usual, "statsInterval").options.map(option => option.value), [1, 2, 5]);
    }

    function test_stats_model_lookups() {
        compare(StatsModel.label("cpu"), "Processor");
        compare(StatsModel.label("gpu"), "Graphics");
        compare(StatsModel.label("memory"), "Memory");
        compare(StatsModel.label("network"), "Network");
        compare(StatsModel.label("storage"), "Storage");
        compare(StatsModel.label("unknown"), "");

        compare(StatsModel.shortLabel("cpu"), "CPU");
        compare(StatsModel.shortLabel("gpu"), "GPU");
        compare(StatsModel.shortLabel("memory"), "RAM");
        compare(StatsModel.shortLabel("network"), "NET");
        compare(StatsModel.shortLabel("storage"), "DISK");
        compare(StatsModel.shortLabel("unknown"), "");

        compare(["cpu", "gpu", "memory", "network", "storage"].map(StatsModel.chipIcon), ["chip", "gpu", "memory", "network", "disk"]);

        compare(StatsModel.tone("cpu"), 0);
        compare(StatsModel.tone("gpu"), 2);
        compare(StatsModel.tone("memory"), 1);
        compare(StatsModel.tone("network"), 0);
        compare(StatsModel.tone("storage"), 3);
        compare(StatsModel.tone("unknown"), 0);

        for (const [cores, text] of [[1, "Chip, 1 core"], [8, "Chip, 8 cores"], [-1, "Chip"]]) {
            StatsModel.snapshot = {
                cpu: {
                    name: "Chip",
                    cores
                }
            };
            compare(StatsModel.device("cpu"), text);
        }
    }

    function test_the_number_of_cores_has_its_plural_form() {
        pluralForms.use("StatsModel");
        for (const [cores, text] of [[1, "1 core"], [4, "few: 4 cores"], [8, "many: 8 cores"]]) {
            StatsModel.snapshot = {
                cpu: {
                    cores
                }
            };
            compare(StatsModel.device("cpu"), text);
        }
    }

    function test_warning_thresholds_and_danger_tint() {
        verify(!StatsModel.isUsageAlert(-1));
        verify(!StatsModel.isUsageAlert(89.9));
        verify(StatsModel.isUsageAlert(90));
        verify(StatsModel.isUsageAlert(98));

        verify(!StatsModel.isTempAlert(-1));
        verify(!StatsModel.isTempAlert(84.9));
        verify(StatsModel.isTempAlert(85));
        verify(StatsModel.isTempAlert(92));

        // Direct isAlert() calls remain safe even before live readings arrive.
        compare(typeof StatsModel.isAlert("cpu"), "boolean");
        compare(typeof StatsModel.isAlert("gpu"), "boolean");
        compare(typeof StatsModel.isAlert("memory"), "boolean");
        compare(typeof StatsModel.isAlert("storage"), "boolean");
        compare(StatsModel.isAlert("network"), false);
        compare(StatsModel.isAlert("unknown"), false);

        // A row that needs the user has the danger color.
        const item = panel({
            cpu: {
                usage: 98
            }
        });
        const row = findChild(item, "statsRow-cpu");
        compare(row.tint, Design.Theme.danger);
        verify(row.control.Accessible.description.startsWith("Too high"), "the state is not a color only");
        // The first arrow key goes from the panel to a row.
        item.forceActiveFocus();
        keyClick(Qt.Key_Down);
        verify(row.control.activeFocus);
        compare(findChild(item, "statsRow-memory").tint, Design.Theme.accent);
        compare(findChild(item, "statsRow-storage").tint, Design.Theme.danger, "one drive is full");
    }

    function test_hidden_chart_skips_sampling() {
        const chart = createTemporaryObject(chartComp, testCase);
        verify(chart !== null);
        const samplesSpy = createTemporaryObject(spyComp, testCase, {
            target: chart,
            signalName: "samplesChanged"
        });
        SystemStats.watch(testCase, true);
        try {
            tryVerify(() => SystemStats.revision > 0, 5000);
            compare(samplesSpy.count, 0, "hidden chart does not re-evaluate samples on stats ticks");
            compare(chart.samples.length, 0);
            compare(chart.path, "");

            // Showing the chart subscribes to history and populates the line.
            chart.visible = true;
            verify(samplesSpy.count >= 1, "showing chart triggers sample evaluation");
            verify(chart.samples.length > 0, "visible chart reads populated memory history");
            verify(chart.path.length > 0, "visible chart generates line path");

            // Hiding it again clears samples and paths.
            chart.visible = false;
            compare(chart.samples.length, 0);
            compare(chart.path, "");
        } finally {
            SystemStats.watch(testCase, false);
        }
    }
}
