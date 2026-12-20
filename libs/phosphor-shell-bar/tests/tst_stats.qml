// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Design as Design
import Phosphor.Shell

TestCase {
    id: testCase

    name: "Stats"
    visible: true
    when: windowShown

    Component {
        id: meterComp
        StatsMemoryMeter {
            width: 306
            used: 20
            cached: 30
            free: 50
            total: 100
        }
    }

    Component {
        id: factsComp
        StatsFacts {
            width: 300
            entries: [["Clock", "4.20 GHz"], ["Temperature", "55°C"], ["Power", "42.0 W"]]
        }
    }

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
        id: cardComp
        StatsCard {
            width: 180
            metric: "cpu"
        }
    }

    Component {
        id: spyComp
        SignalSpy {}
    }

    // Two colors within rounding of each other: a color read back from its
    // text has 8 bits a channel.
    function nearColor(a, b) {
        return Math.abs(a.r - b.r) < 0.01 && Math.abs(a.g - b.g) < 0.01 && Math.abs(a.b - b.b) < 0.01 && Math.abs(a.a - b.a) < 0.01;
    }
    // Every item under `item` (itself included) that `pick` accepts.
    function itemsUnder(item, pick) {
        const out = [];
        const walk = node => {
            if (pick(node))
                out.push(node);
            for (let i = 0; i < node.children.length; ++i)
                walk(node.children[i]);
        };
        walk(item);
        return out;
    }
    // A state border stays when its control gets keyboard focus, and the
    // focus is one ring outside it.
    function checkStateKeepsItsBorder(control, background, stateColor) {
        verify(nearColor(background.border.color, stateColor), "the state border is " + background.border.color);
        const before = Qt.color(background.border.color.toString());
        const width = background.border.width;
        const rings = itemsUnder(background, node => node !== background && (node.control === control || node.target === control) && node.border !== undefined);
        compare(rings.length, 1);
        verify(!rings[0].visible);
        control.forceActiveFocus(Qt.TabFocusReason);
        verify(control.visualFocus);
        // A Behavior on the border has time to run.
        wait(400);
        verify(nearColor(background.border.color, before), "the focus changed the state border to " + background.border.color);
        compare(background.border.width, width, "the focus changed the width of the state border");
        verify(rings[0].visible);
        verify(rings[0].x < 0, "the ring is outside the control");
    }
    function test_anAlertCardKeepsItsBorderWithFocus() {
        const card = createTemporaryObject(cardComp, testCase, {
            alert: true
        });
        checkStateKeepsItsBorder(card, card.background, Qt.alpha(Design.Theme.danger, 0.72));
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

        compare(StatsModel.icon("cpu"), "cpu");
        compare(StatsModel.icon("gpu"), "video-card");
        compare(StatsModel.icon("memory"), "memory");
        compare(StatsModel.icon("network"), "network-transfer");
        compare(StatsModel.icon("storage"), "drive-harddisk");
        compare(StatsModel.icon("unknown"), "utilities-system-monitor");

        compare(StatsModel.tone("cpu"), 0);
        compare(StatsModel.tone("gpu"), 2);
        compare(StatsModel.tone("memory"), 1);
        compare(StatsModel.tone("network"), 0);
        compare(StatsModel.tone("storage"), 3);
        compare(StatsModel.tone("unknown"), 0);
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

        const card = createTemporaryObject(cardComp, testCase, {
            alert: false
        });
        verify(card !== null);
        verify(card.tint !== Design.Theme.danger);
        card.alert = true;
        compare(card.tint, Design.Theme.danger);

        const meter = createTemporaryObject(meterComp, testCase, {
            tint: Design.Theme.danger
        });
        verify(meter !== null);
        compare(meter.children[0].color, Design.Theme.danger);
    }

    function test_memory_meter_reuses_delegates_on_update() {
        const meter = createTemporaryObject(meterComp, testCase);
        verify(meter !== null);
        const seg0 = meter.children[0];
        const seg1 = meter.children[1];
        const seg2 = meter.children[2];
        verify(seg0 !== null && seg1 !== null && seg2 !== null);
        compare(Math.round(seg0.width), 60);
        compare(Math.round(seg1.width), 90);
        compare(Math.round(seg2.width), 150);

        meter.used = 50;
        meter.cached = 25;
        meter.free = 25;

        verify(meter.children[0] === seg0, "first segment item stays alive");
        verify(meter.children[1] === seg1, "second segment item stays alive");
        verify(meter.children[2] === seg2, "third segment item stays alive");
        compare(Math.round(seg0.width), 150);
        compare(Math.round(seg1.width), 75);
        compare(Math.round(seg2.width), 75);
    }

    function test_facts_reuses_delegates_on_value_update() {
        const facts = createTemporaryObject(factsComp, testCase);
        verify(facts !== null);
        const row = facts.children[1];
        const item0 = row.children[0];
        const item1 = row.children[1];
        const item2 = row.children[2];
        verify(item0 !== null && item1 !== null && item2 !== null);
        compare(item0.children[1].text, "4.20 GHz");

        facts.entries = [["Clock", "4.80 GHz"], ["Temperature", "62°C"], ["Power", "58.5 W"]];

        verify(row.children[0] === item0, "fact column 0 stays alive");
        verify(row.children[1] === item1, "fact column 1 stays alive");
        verify(row.children[2] === item2, "fact column 2 stays alive");
        compare(item0.children[1].text, "4.80 GHz");
        compare(item1.children[1].text, "62°C");
        compare(item2.children[1].text, "58.5 W");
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
            compare(chart.paths.line, "");
            compare(chart.paths.area, "");

            // Showing the chart subscribes to history and populates line and area paths.
            chart.visible = true;
            verify(samplesSpy.count >= 1, "showing chart triggers sample evaluation");
            verify(chart.samples.length > 0, "visible chart reads populated memory history");
            verify(chart.paths.line.length > 0, "visible chart generates line path");
            verify(chart.paths.area.length > 0, "visible chart generates area path");

            // Hiding it again clears samples and paths.
            chart.visible = false;
            compare(chart.samples.length, 0);
            compare(chart.paths.line, "");
            compare(chart.paths.area, "");
        } finally {
            SystemStats.watch(testCase, false);
        }
    }
}
