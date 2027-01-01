// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Design as Design
import "../../../tests/qml/FocusChecks.js" as FocusChecks

TestCase {
    id: tests
    name: "CalendarNavigation"
    when: windowShown
    visible: true
    width: 400
    height: 600
    Component {
        id: calendar
        CalendarPanel {}
    }
    // The ring of a day in the first and in the last column shows whole in
    // the clip of the calendar.
    function test_theRingOfADayAtAnEdgeShowsWhole() {
        const view = createTemporaryObject(calendar, tests);
        // A month of six weeks.
        view.selectDate(new Date(2026, 7, 12));
        waitForRendering(view);
        const flick = findChild(view, "calendar-days-view");
        verify(flick !== null);
        const days = FocusChecks.itemsUnder(view, node => node.dateValue !== undefined && node.index !== undefined);
        compare(days.length, 42);
        verify(days[0].width > 30, "a day is " + days[0].width + " px wide");
        for (const index of [0, 6, 35, 41]) {
            const day = days.find(d => d.index === index);
            const ring = FocusChecks.itemsUnder(day.background, node => node.control === day)[0];
            day.forceActiveFocus(Qt.TabFocusReason);
            verify(ring.visible, "day " + index);
            verify(FocusChecks.ringInside(ring, flick), "the ring of day " + index + " is inside the clip");
        }
        // The ring of a day does not cover the day next to it or under it.
        const first = days.find(d => d.index === 8);
        const ring = FocusChecks.itemsUnder(first.background, node => node.control === first)[0];
        first.forceActiveFocus(Qt.TabFocusReason);
        for (const other of [days.find(d => d.index === 9), days.find(d => d.index === 15)]) {
            const r = ring.mapToItem(other, 0, 0);
            // Half a pixel of rounding: the days have fractional widths.
            const covers = r.x + ring.width > 0.5 && r.x < other.width - 0.5 && r.y + ring.height > 0.5 && r.y < other.height - 0.5;
            verify(!covers, "the ring of day 8 covers day " + other.index + " at " + r.x + "," + r.y);
        }
    }
    // The buttons for the month go on while the user holds a key, and a day does not.
    function test_aHeldButtonStepsThroughTheMonths_data() {
        return [
            {
                tag: "before",
                icon: "chevronLeft",
                direction: -1
            },
            {
                tag: "after",
                icon: "chevronRight",
                direction: 1
            }
        ];
    }
    function test_aHeldButtonStepsThroughTheMonths(data) {
        const view = createTemporaryObject(calendar, tests);
        waitForRendering(view);
        const months = () => view.displayedMonth.getFullYear() * 12 + view.displayedMonth.getMonth();
        const start = months();
        const steps = () => (months() - start) * data.direction;
        const button = FocusChecks.itemsUnder(view, node => node.iconName === data.icon)[0];
        button.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        compare(steps(), 1);
        mouseClick(button);
        compare(steps(), 2);
        heldKey.press(view, Qt.Key_Space);
        tryVerify(() => {
            heldKey.repeat(view, Qt.Key_Space);
            return steps() >= 5;
        });
        heldKey.release(view, Qt.Key_Space);
        const end = steps();
        verify(!button.down);
        wait(300);
        compare(steps(), end);
        // The pointer does the same.
        mousePress(button);
        tryVerify(() => steps() >= end + 3);
        mouseRelease(button);
        verify(!button.down);
    }
    function test_aHeldSpaceSelectsADayOneTime() {
        const view = createTemporaryObject(calendar, tests);
        waitForRendering(view);
        const day = FocusChecks.itemsUnder(view, node => node.dateValue !== undefined && node.index === 10)[0];
        let presses = 0;
        day.clicked.connect(() => ++presses);
        day.forceActiveFocus(Qt.TabFocusReason);
        heldKey.hold(view, Qt.Key_Space);
        compare(presses, 1);
    }
    // Each day name sits over the column of its days.
    function test_theDayNamesLineUpWithTheDays() {
        const view = createTemporaryObject(calendar, tests);
        waitForRendering(view);
        const days = FocusChecks.itemsUnder(view, node => node.dateValue !== undefined && node.index !== undefined);
        const names = FocusChecks.itemsUnder(view, node => node.objectName === "calendar-day-name");
        compare(names.length, 7);
        for (let column = 0; column < 7; ++column) {
            const day = days.find(d => d.index === column);
            const name = names.find(n => n.index === column);
            const dayCenter = day.mapToItem(view, day.width / 2, 0).x;
            const nameCenter = name.mapToItem(view, name.width / 2, 0).x;
            fuzzyCompare(nameCenter, dayCenter, 0.5, "column " + column);
        }
    }
    // Today is a round accent mark, and another selected day is a square one.
    function test_todayIsRoundAndASelectedDayIsSquare() {
        const view = createTemporaryObject(calendar, tests);
        const today = view.today;
        view.selectDate(new Date(today.getFullYear(), today.getMonth(), today.getDate() === 10 ? 11 : 10));
        const days = FocusChecks.itemsUnder(view, node => node.dateValue !== undefined && node.index !== undefined);
        const now = findChild(days.find(d => d.isToday), "calendarDayMark");
        const selected = findChild(days.find(d => d.selected), "calendarDayMark");
        verify(now !== null && selected !== null);
        verify(Qt.colorEqual(now.color, Design.Theme.accent));
        compare(now.radius, now.height / 2);
        verify(Qt.colorEqual(selected.color, Design.Theme.selected));
        verify(selected.radius < selected.height / 2);
        // The focus changes no fill: it is a ring outside the mark.
        const day = days.find(d => d.selected);
        day.forceActiveFocus(Qt.TabFocusReason);
        verify(FocusChecks.itemsUnder(day, node => node.control === day)[0].visible);
        verify(Qt.colorEqual(selected.color, Design.Theme.selected));
    }
    function test_anEventIsReadWithItsTimeAndDetail() {
        const view = createTemporaryObject(calendar, tests, {
            "agenda": {
                "name": "Calendar",
                "eventsForDate": () => [
                        {
                            "title": "Review",
                            "time": "14:00",
                            "detail": "Room 2"
                        }
                    ]
            }
        });
        const row = findChild(view, "calendarEvent");
        verify(row);
        compare(row.Accessible.name, "Review, 14:00, Room 2");
    }
    // The detail comes from a calendar, so the tooltip shows its markup as text.
    function test_theTooltipOfAnEventHasItsDetailAsText() {
        const view = createTemporaryObject(calendar, tests, {
            "agenda": {
                "name": "Calendar",
                "eventsForDate": () => [
                        {
                            "title": "Review",
                            "time": "14:00",
                            "detail": "<b>Room 2</b>"
                        }
                    ]
            }
        });
        verify(waitForRendering(view));
        const row = findChild(view, "calendarEvent");
        const tip = findChild(row, "calendarEventTip");
        verify(!tip.visible);
        mouseMove(row, row.width / 2, row.height / 2);
        tryVerify(() => tip.visible);
        compare(tip.contentItem.text, "<b>Room 2</b>");
        compare(tip.contentItem.textFormat, Text.PlainText);
        compare(tip.contentItem.font.weight, Design.Metrics.weightBody);
    }
    // The grid has the weeks of the month, and the panel is lower without a sixth one.
    function test_anEmptyWeekDoesNotShow() {
        const view = createTemporaryObject(calendar, tests);
        const shown = () => FocusChecks.itemsUnder(view, node => node.dateValue !== undefined && node.index !== undefined && node.visible).length;
        view.selectDate(new Date(2026, 7, 1));
        compare(shown(), 42);
        verify(waitForRendering(view));
        const six = view.implicitHeight;
        view.selectDate(new Date(2026, 8, 1));
        compare(shown(), 35);
        tryVerify(() => view.implicitHeight < six);
        // February 2027 starts on a Monday.
        view.selectDate(new Date(2027, 1, 1));
        compare(shown(), 28);
    }
    function test_monthEndAndLeapYear() {
        const view = createTemporaryObject(calendar, tests);
        verify(view);
        view.selectDate(new Date(2024, 0, 31));
        view.browseMonth(1);
        compare(view.selectedDate.getMonth(), 1);
        compare(view.selectedDate.getDate(), 29);
        view.stepDay(1);
        compare(view.selectedDate.getMonth(), 2);
        compare(view.selectedDate.getDate(), 1);
        view.stepDay(-1);
        compare(view.selectedDate.getDate(), 29);
        verify(!view.sameDay(new Date(2024, 1, 12), new Date(2024, 2, 12)));
    }
    function test_todayUsesTheLocalCalendarDate() {
        const before = new Date();
        const view = createTemporaryObject(calendar, tests);
        const after = new Date();
        verify(view);
        const matches = sample => view.today.getFullYear() === sample.getFullYear() && view.today.getMonth() === sample.getMonth() && view.today.getDate() === sample.getDate() && view.title === String(sample.getHours()).padStart(2, "0") + ":" + String(sample.getMinutes()).padStart(2, "0");
        verify(matches(before) || matches(after), `today=${view.today} title=${view.title} before=${before} after=${after}`);
    }
    // CTest runs the next two tests again in German, in Polish, where the month
    // has a different form with a day and without one, and in Japanese, where the
    // year is first.
    function test_theHeadingHasTheLanguageOfTheLocale() {
        const view = createTemporaryObject(calendar, tests);
        view.selectDate(new Date(2026, 9, 14));
        const heading = FocusChecks.itemsUnder(view, node => node.canGoBack !== undefined && node.text !== undefined)[0];
        const locale = Qt.locale();
        if (expectedLocale !== "")
            compare(locale.name, expectedLocale);
        // The languages in which CTest runs this test.
        const known = {
            de_DE: "Oktober 2026",
            pl_PL: "październik 2026",
            ja_JP: "2026年10月"
        };
        compare(heading.text, known[locale.name] ?? view._heading(new Date(2026, 9, 14), locale));
    }
    // The long date starts with the year in Japanese, Chinese, Korean,
    // Hungarian, Lithuanian and Basque. Latvian starts with the weekday, and
    // Kazakh has the day between the year and the month. Basque has the ending of
    // the month as quoted text.
    function test_theHeadingHasTheOrderOfTheLocale_data() {
        return [
            {
                tag: "en_US",
                heading: "October 2026"
            },
            {
                tag: "de_DE",
                heading: "Oktober 2026"
            },
            {
                tag: "ja_JP",
                heading: "2026年10月"
            },
            {
                tag: "zh_CN",
                heading: "2026年10月"
            },
            {
                tag: "ko_KR",
                heading: "2026년 10월"
            },
            {
                tag: "hu_HU",
                heading: "2026. október"
            },
            {
                tag: "lt_LT",
                heading: "2026 m. spalis"
            },
            {
                tag: "lv_LV",
                heading: "oktobris 2026"
            },
            {
                tag: "kk_KZ",
                heading: "Қазан 2026"
            },
            {
                tag: "eu_ES",
                heading: "2026(e)ko urria"
            }
        ];
    }
    function test_theHeadingHasTheOrderOfTheLocale(data) {
        const view = createTemporaryObject(calendar, tests);
        compare(view._heading(new Date(2026, 9, 1), Qt.locale(data.tag)), data.heading);
    }
    // A letter in quoted text is not a day, a month or a year.
    function test_quotedTextIsNoLetterOfTheFormat() {
        const view = createTemporaryObject(calendar, tests);
        const named = view._yearFirst("yyyy 'dMy' MMMM d");
        compare(named.format, "yyyy 'dMy' ");
        verify(named.named);
        const number = view._yearFirst("yyyy'y'M'd' d");
        compare(number.format, "yyyy'y'M'd'");
        verify(!number.named);
        // Two quotes in quoted text are one quote of the text.
        compare(view._yearFirst("yyyy'y''M'M'm' d").format, "yyyy'y''M'M'm'");
        compare(view._yearFirst("yyyy 'M' d MMMM"), null);
        compare(view._yearFirst("'yyyy M d' d MMMM yyyy"), null);
    }
    function test_aDayHasTheLanguageOfTheLocale() {
        const view = createTemporaryObject(calendar, tests);
        view.selectDate(new Date(2026, 9, 14));
        const day = FocusChecks.itemsUnder(view, node => node.dateValue !== undefined && view.sameDay(node.dateValue, view.selectedDate))[0];
        const name = day.Accessible.name;
        verify(name.includes(Qt.locale().dayName(3)) && name.includes(Qt.locale().monthName(9)), name);
    }
    function test_keyboardNavigation() {
        const view = createTemporaryObject(calendar, tests);
        verify(view);
        view.selectDate(new Date(2026, 11, 31));
        view.forceActiveFocus();
        keyClick(Qt.Key_Right);
        compare(view.selectedDate.getFullYear(), 2027);
        compare(view.selectedDate.getMonth(), 0);
        compare(view.selectedDate.getDate(), 1);
        keyClick(Qt.Key_Home);
        verify(view.sameDay(view.selectedDate, view.today));
    }
    function test_agendaFollowsTheSelectedLocalDate() {
        const provider = {
            name: "Calendar",
            eventsForDate: date => date.getDate() === 12 ? [
                    {
                        time: "11:00",
                        title: "Review"
                    }
                ] : []
        };
        const view = createTemporaryObject(calendar, tests, {
            agenda: provider
        });
        view.selectDate(new Date(2026, 8, 12, 12));
        compare(view.events.length, 1);
        verify(view.hasEvents(view.selectedDate));
        view.stepDay(1);
        compare(view.events.length, 0);
        verify(!view.hasEvents(view.selectedDate));
        view.clock = {
            hours: 10,
            minutes: 24,
            date: new Date(2026, 8, 12, 12),
            timeZoneName: "Kolkata",
            timeZoneAbbreviation: "IST",
            utcOffsetMinutes: 330
        };
        compare(view.utcOffset, "UTC +05:30");
    }
    function test_unconnected_shows_add_calendar_action() {
        const view = createTemporaryObject(calendar, tests.parent);
        verify(view);
        waitForRendering(view);
        const addBtn = findChild(view, "calendarAddAccount");
        verify(addBtn !== null);
        verify(addBtn.visible);
        let requested = 0;
        view.addCalendarRequested.connect(() => ++requested);
        mouseClick(addBtn);
        compare(requested, 1);

        view.agenda = {
            name: "Calendar",
            eventsForDate: () => []
        };
        verify(!addBtn.visible);

        // Today button appears when browsing away and returns to today when clicked.
        const todayBtn = findChild(view, "calendarTodayButton");
        verify(todayBtn !== null);
        verify(!todayBtn.visible);
        view.browseMonth(1);
        verify(todayBtn.visible);
        verify(waitForRendering(view));
        mouseClick(todayBtn);
        verify(view.sameDay(view.selectedDate, view.today));
        verify(!todayBtn.visible);
    }
}
