// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Design as Design
import Phosphor.Shell
import Phosphor.Theme
import "../../../tests/qml/FocusChecks.js" as FocusChecks

// The default look of the chips: a picture or an icon with one short value, and
// the rest in the accessible name.
Item {
    id: root

    width: 700
    height: 200

    Component {
        id: clockComp

        Clock {}
    }
    Component {
        id: systemClockComp

        SystemClock {}
    }
    Component {
        id: launcherComp

        LauncherButton {}
    }
    Component {
        id: statsComp

        SystemMetrics {}
    }
    Component {
        id: readoutComp

        StatsReadout {}
    }

    Component {
        id: barComp

        Item {
            property bool barBodyOpen: false
            property alias tip: barTip

            width: 100
            height: 30

            BarTip {
                id: barTip

                shown: true
                delay: 0
                text: "Tip"
            }
        }
    }

    TestCase {
        name: "BarChips"
        when: windowShown

        // BAR-06: the time alone. The date is in the name and in the tooltip.
        function test_theClockShowsTheTime() {
            const clock = createTemporaryObject(clockComp, root);
            verify(/^\d\d:\d\d$/.test(clock.label), clock.label);
            verify(clock.Accessible.name.includes(clock.dateText));
            verify(clock.Accessible.name.includes(clock.timeText));
            verify(!clock.active);
            clock.expanded = true;
            verify(clock.active);
        }

        // The whole date, in the zone of the process. CTest runs this test again
        // west and east of UTC.
        function test_theClockNamesTheLocalDate() {
            if (expectedUtcOffset !== "")
                compare(-new Date(2027, 0, 1).getTimezoneOffset(), Number(expectedUtcOffset), "the offset of the zone");
            const longDate = date => date.toLocaleDateString(Qt.locale(), Locale.LongFormat);
            const before = longDate(new Date());
            const clock = createTemporaryObject(clockComp, root);
            const after = longDate(new Date());
            verify(clock.dateText === before || clock.dateText === after, `"${clock.dateText}" is not "${after}"`);
        }

        function test_theClockNamesTheDateAroundMidnight_data() {
            return [
                {
                    tag: "before",
                    hours: 23,
                    minutes: 59,
                    time: "23:59",
                    day: [2026, 11, 31]
                },
                {
                    tag: "after",
                    hours: 0,
                    minutes: 0,
                    time: "00:00",
                    day: [2027, 0, 1]
                }
            ];
        }
        function test_theClockNamesTheDateAroundMidnight(data) {
            // A QDate reaches QML as 00:00 UTC of its day, in each zone.
            const real = createTemporaryObject(systemClockComp, root);
            compare(real.date.getTime() % 86400000, 0);
            const clock = createTemporaryObject(clockComp, root, {
                clock: {
                    hours: data.hours,
                    minutes: data.minutes,
                    date: new Date(Date.UTC(...data.day))
                }
            });
            compare(clock.timeText, data.time);
            compare(clock.dateText, new Date(...data.day, 12).toLocaleDateString(Qt.locale(), Locale.LongFormat));
        }

        // BAR-05: one icon with one value, the processor.
        function test_theStatsShowTheProcessorAlone() {
            compare(Appearance.settings.statsStyle, "numbers");
            compare(Array.from(Appearance.settings.statsMetrics), ["cpu"]);
            const stats = createTemporaryObject(statsComp, root);
            verify(findChild(stats, "stat-cpu"));
            compare(findChild(stats, "stat-memory"), null);
            verify(stats.implicitWidth < 90);
            verify(stats.Accessible.name.includes("Processor"));
        }

        function test_eachStatsStyleHasASize_data() {
            return [
                {
                    "tag": "numbers",
                    "least": 30
                },
                {
                    "tag": "meters",
                    "least": 12
                },
                {
                    "tag": "traces",
                    "least": 120
                }
            ];
        }
        function test_eachStatsStyleHasASize(row) {
            const readout = createTemporaryObject(readoutComp, root, {
                "style": row.tag,
                "metrics": ["cpu", "gpu", "memory"]
            });
            verify(waitForRendering(readout));
            verify(readout.implicitWidth >= row.least, readout.implicitWidth);
            verify(readout.implicitHeight <= 24);
        }

        // The widgets at the side of the value do not move when it gets a digit.
        function test_theValueKeepsItsWidth() {
            const readout = createTemporaryObject(readoutComp, root, {
                "style": "numbers",
                "metrics": ["cpu"],
                "reading": () => "9%"
            });
            const oneDigit = readout.implicitWidth;
            verify(oneDigit > 30);
            readout.reading = () => "10%";
            compare(readout.implicitWidth, oneDigit);
            readout.reading = () => "—";
            compare(readout.implicitWidth, oneDigit);
        }

        // Other programs choose the names of apps and devices. The tray and the status chip show
        // them in this tooltip, and markup in a name shows as text.
        function test_theTooltipShowsMarkupAsText() {
            const bar = createTemporaryObject(barComp, root);
            tryCompare(bar.tip, "opened", true);
            bar.tip.text = "Files";
            const plain = bar.tip.contentItem.implicitWidth;
            bar.tip.text = "<b>Files</b>";
            compare(bar.tip.contentItem.textFormat, Text.PlainText);
            verify(bar.tip.contentItem.implicitWidth > plain * 1.5);
        }

        // The logo is the cyan of the brand, or the color of the wallpaper with its palette.
        function test_theLogoFollowsThePalette_data(): var {
            return [
                {
                    tag: "dark",
                    dark: true,
                    brand: "#22d3ee",
                    primary: "#ffb786"
                },
                {
                    tag: "light",
                    dark: false,
                    brand: "#0e7490",
                    primary: "#8b5023"
                }
            ];
        }
        function test_theLogoFollowsThePalette(data): void {
            const palette = Design.Theme.palette;
            const button = createTemporaryObject(launcherComp, root);
            const logo = FocusChecks.itemsUnder(button, node => node.name === "phosphor")[0];
            verify(logo);
            Design.Theme.palette = {
                dark: data.dark,
                primary: "#2563eb",
                brand_stop_0: "#22d3ee"
            };
            const brand = logo.color.toString();
            Design.Theme.palette = {
                dark: data.dark,
                primary: data.primary,
                brand_stop_0: data.primary
            };
            const wallpaper = logo.color.toString();
            Design.Theme.palette = palette;
            compare(brand, data.brand);
            compare(wallpaper, data.primary);
        }

        // The tooltip has the text that the chips do not draw. It never covers a
        // drawer, and a long text wraps.
        function test_theTooltip() {
            const bar = createTemporaryObject(barComp, root);
            tryCompare(bar.tip, "opened", true);
            const oneLine = bar.tip.height;
            bar.tip.text = "A long title of a track ".repeat(12);
            tryVerify(() => bar.tip.height > oneLine);
            verify(bar.tip.width <= 360);
            bar.barBodyOpen = true;
            tryCompare(bar.tip, "visible", false);
            bar.barBodyOpen = false;
            tryCompare(bar.tip, "opened", true);
        }
    }
}
