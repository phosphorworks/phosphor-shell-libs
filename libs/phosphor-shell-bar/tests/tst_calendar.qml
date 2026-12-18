// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar

TestCase {
    id: tests
    name: "CalendarNavigation"
    when: windowShown
    Component {
        id: calendar
        CalendarPanel {}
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
        mouseClick(todayBtn);
        verify(view.sameDay(view.selectedDate, view.today));
        verify(!todayBtn.visible);
    }
}
