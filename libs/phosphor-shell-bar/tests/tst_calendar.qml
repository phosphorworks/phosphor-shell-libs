// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Theme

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
    function test_aSelectedDayKeepsItsBorderWithFocus() {
        const view = createTemporaryObject(calendar, tests);
        const days = itemsUnder(view, node => node.selected === true && node.dateValue !== undefined);
        compare(days.length, 1);
        checkStateKeepsItsBorder(days[0], days[0].background, Appearance.text);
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
