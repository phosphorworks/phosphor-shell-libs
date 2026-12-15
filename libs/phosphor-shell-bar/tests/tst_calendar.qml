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
    Component {
        id: appearance
        AppearancePanel {}
    }
    Component {
        id: appearanceSession
        QtObject {
            property real scrollOffset: 260
            property bool editingLayout: false
            property bool advanced: true
        }
    }
    function test_appearanceRetainsItsPlace() {
        const session = createTemporaryObject(appearanceSession, tests);
        const view = createTemporaryObject(appearance, tests, {
            sessionState: session,
            width: 285,
            height: 600
        });
        tryCompare(view, "ready", true);
        compare(view.advanced, true);
        const scroll = findChild(view, "appearanceScroll");
        verify(scroll);
        compare(scroll.contentY, 260);
        scroll.contentY = 310;
        compare(session.scrollOffset, 310);
        verify(scroll.contentHeight > scroll.height);
        scroll.contentY = 0;
        const density = findChild(view, "appearanceChoice-density");
        verify(density);
        density.forceActiveFocus();
        tryVerify(() => scroll.contentY > 0);
        const point = density.mapToItem(scroll, 0, 0);
        verify(point.y >= 0 && point.y + density.height <= scroll.height + 1);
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
    function test_appearanceControlsLoad() {
        const view = createTemporaryObject(appearance, tests);
        verify(view);
        verify(view.implicitWidth > 0);
        verify(view.implicitHeight > 0);
    }
}
