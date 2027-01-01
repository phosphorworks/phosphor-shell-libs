// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets
import Phosphor.Shell

FocusScope {
    id: root
    property var clock: systemClock
    // Calendar providers return {time, title, detail, color} for a local date.
    property var agenda: null
    readonly property var events: {
        if (!agenda)
            return [];
        void agenda.revision;
        return agenda.eventsForDate(selectedDate) || [];
    }
    readonly property string title: String(clock.hours).padStart(2, "0") + ":" + String(clock.minutes).padStart(2, "0")
    readonly property string utcOffset: {
        const offset = clock.utcOffsetMinutes;
        return "UTC " + (offset < 0 ? "−" : "+") + String(Math.floor(Math.abs(offset) / 60)).padStart(2, "0") + ":" + String(Math.abs(offset) % 60).padStart(2, "0");
    }
    signal closeRequested
    signal addCalendarRequested
    property real railT: 0.5
    property bool inDrawer: false
    readonly property bool _onToday: displayedMonth.getFullYear() === today.getFullYear() && displayedMonth.getMonth() === today.getMonth() && sameDay(selectedDate, today)
    // Seven days of 34 px, and the room of the focus rings between and around them.
    implicitWidth: 7 * 34 + 8 * Design.Metrics.focusOffset + 2 * Design.Metrics.pad
    implicitHeight: layout.implicitHeight + Design.Metrics.pad * 2 + 2 * Design.Metrics.focusOffset
    SystemClock {
        id: systemClock
        precision: SystemClock.Minutes
    }
    // QDate crosses into JavaScript at UTC midnight. Rebuild a local
    // calendar date explicitly so western time zones do not select yesterday.
    readonly property date today: {
        const parts = Qt.formatDate(clock.date, "yyyy-MM-dd").split("-");
        return new Date(Number(parts[0]), Number(parts[1]) - 1, Number(parts[2]), 12);
    }
    property date selectedDate: new Date(today.getFullYear(), today.getMonth(), today.getDate())
    property date displayedMonth: new Date(selectedDate.getFullYear(), selectedDate.getMonth(), 1)
    property int firstWeekday: 1
    readonly property int lead: (displayedMonth.getDay() - firstWeekday + 7) % 7
    readonly property int weeks: Math.ceil((lead + new Date(displayedMonth.getFullYear(), displayedMonth.getMonth() + 1, 0).getDate()) / 7)

    function sameDay(a: date, b: date): bool {
        return a.getFullYear() === b.getFullYear() && a.getMonth() === b.getMonth() && a.getDate() === b.getDate();
    }
    // Qt has no format for a month with its year. A locale whose long date starts
    // with the year, then the month, then the day gives the start of that date,
    // such as "yyyy年M月". Each other locale has the month before the year.
    function _heading(month: date, locale: var): string {
        const name = locale.standaloneMonthName(month.getMonth());
        const start = _yearFirst(locale.dateFormat(Locale.LongFormat));
        if (!start)
            return name + " " + month.toLocaleDateString(locale, "yyyy");
        const text = month.toLocaleDateString(locale, start.format);
        return start.named ? text + name : text;
    }
    // The start of a long date format up to the day, or null when the order is a
    // different one. A month that is a name is not in it: the heading has the
    // name without a day, which is a different word in some languages. The text
    // after the name can belong to the form with a day, so it is left out too.
    function _yearFirst(format: string): var {
        // A letter in quoted text is no letter of the format. The blanks keep
        // the places.
        const letters = format.replace(/'[^']*'/g, quoted => " ".repeat(quoted.length));
        const found = /^(y+[^dMy]*)(M+)[^dMy]*(?=d)/.exec(letters);
        if (!found)
            return null;
        const named = found[2].length > 2;
        return {
            format: named ? format.slice(0, found[1].length) : format.slice(0, found[0].length).trim(),
            named: named
        };
    }
    function browseMonth(delta: int): void {
        displayedMonth = new Date(displayedMonth.getFullYear(), displayedMonth.getMonth() + delta, 1);
        const last = new Date(displayedMonth.getFullYear(), displayedMonth.getMonth() + 1, 0).getDate();
        selectedDate = new Date(displayedMonth.getFullYear(), displayedMonth.getMonth(), Math.min(selectedDate.getDate(), last));
    }
    function selectDate(value: date): void {
        selectedDate = value;
        displayedMonth = new Date(value.getFullYear(), value.getMonth(), 1);
    }
    function stepDay(delta: int): void {
        selectDate(new Date(selectedDate.getFullYear(), selectedDate.getMonth(), selectedDate.getDate() + delta));
    }
    focus: true
    Component.onCompleted: forceActiveFocus()
    Keys.onLeftPressed: stepDay(-1)
    Keys.onRightPressed: stepDay(1)
    Keys.onUpPressed: stepDay(-7)
    Keys.onDownPressed: stepDay(7)
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Home) {
            selectDate(today);
            event.accepted = true;
        } else if (event.key === Qt.Key_PageUp) {
            browseMonth(-1);
            event.accepted = true;
        } else if (event.key === Qt.Key_PageDown) {
            browseMonth(1);
            event.accepted = true;
        }
    }

    Keys.onEscapePressed: closeRequested()
    function hasEvents(date) {
        if (!agenda)
            return false;
        void agenda.revision;
        return (agenda.eventsForDate(date) || []).length > 0;
    }
    ShellSurface {
        anchors.fill: parent
        visible: !root.inDrawer
        railT: root.railT
    }
    Flickable {
        objectName: "calendar-days-view"
        anchors.fill: parent
        anchors.margins: Design.Metrics.pad
        contentWidth: width
        // The room of a focus ring on each side: a day at an edge shows its
        // whole ring inside the clip.
        contentHeight: layout.implicitHeight + 2 * Design.Metrics.focusOffset
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        ColumnLayout {
            id: layout
            x: Design.Metrics.focusOffset
            y: Design.Metrics.focusOffset
            width: parent.width - 2 * Design.Metrics.focusOffset
            spacing: 0
            Design.PanelHeader {
                Layout.fillWidth: true
                canGoBack: false
                text: root._heading(root.displayedMonth, Qt.locale())
                Design.PushButton {
                    objectName: "calendarTodayButton"
                    visible: !root._onToday
                    flat: true
                    text: qsTr("Today")
                    font.pixelSize: Design.Metrics.textBody
                    onClicked: root.selectDate(root.today)
                }
                Design.IconButton {
                    iconName: "chevronLeft"
                    text: qsTr("Previous month")
                    autoRepeat: true
                    onClicked: root.browseMonth(-1)
                }
                Design.IconButton {
                    iconName: "chevronRight"
                    text: qsTr("Next month")
                    autoRepeat: true
                    onClicked: root.browseMonth(1)
                }
            }
            Row {
                Layout.fillWidth: true
                Layout.topMargin: Design.Metrics.gap
                // The spacing of the days, so each name sits over its column.
                spacing: Design.Metrics.focusOffset
                Repeater {
                    model: 7
                    Text {
                        objectName: "calendar-day-name"
                        required property int index
                        width: (parent.width - 6 * Design.Metrics.focusOffset) / 7
                        height: Design.Metrics.lineCaption + Design.Metrics.space8
                        text: Qt.locale().standaloneDayName((root.firstWeekday + index) % 7, Locale.NarrowFormat)
                        horizontalAlignment: Text.AlignHCenter
                        color: Design.Theme.muted
                        font.family: Design.Metrics.fontUi
                        font.pixelSize: Design.Metrics.textCaption
                        font.weight: Design.Metrics.weightBody
                    }
                }
            }
            Grid {
                Layout.fillWidth: true
                Layout.topMargin: Design.Metrics.space2
                columns: 7
                // The ring of a day reaches 4 px out: the next day starts
                // after it.
                columnSpacing: Design.Metrics.focusOffset
                rowSpacing: Design.Metrics.focusOffset
                Repeater {
                    model: 42
                    AbstractButton {
                        id: day
                        Keys.forwardTo: Design.HeldKeys
                        required property int index
                        readonly property date dateValue: new Date(root.displayedMonth.getFullYear(), root.displayedMonth.getMonth(), index - root.lead + 1, 12)
                        readonly property bool selected: root.sameDay(dateValue, root.selectedDate)
                        readonly property bool isToday: root.sameDay(dateValue, root.today)
                        readonly property bool inMonth: dateValue.getMonth() === root.displayedMonth.getMonth()
                        // The delegates stay when the number of weeks changes, so
                        // a day keeps the focus.
                        visible: index < root.weeks * 7
                        width: (parent.width - 6 * Design.Metrics.focusOffset) / 7
                        height: Appearance.compact ? 31 : 34
                        Accessible.name: dateValue.toLocaleDateString(Qt.locale(), Locale.LongFormat)
                        Accessible.description: isToday ? qsTr("Today") : ""
                        Accessible.role: Accessible.Button
                        checkable: true
                        autoExclusive: true
                        checked: selected
                        onClicked: root.selectDate(dateValue)
                        background: Item {
                            Rectangle {
                                id: dayMark
                                objectName: "calendarDayMark"
                                anchors.centerIn: parent
                                width: Math.min(parent.width, parent.height)
                                height: width
                                // Today is a round mark, and another selected day is a square one.
                                radius: day.isToday ? height / 2 : Design.Metrics.radiusControl
                                color: day.isToday ? Design.Theme.accent : day.selected ? Design.Theme.selected : day.enabled && day.hovered ? Design.Theme.hover : "transparent"
                            }
                            FocusRing {
                                parent: dayMark
                                control: day
                                controlRadius: dayMark.radius
                            }
                        }
                        contentItem: Text {
                            text: day.dateValue.getDate()
                            font.family: Design.Metrics.fontUi
                            font.features: {
                                "tnum": 1
                            }
                            font.pixelSize: Design.Metrics.textBody
                            font.weight: day.isToday ? Design.Metrics.weightStrong : Design.Metrics.weightBody
                            color: day.isToday ? Design.Theme.ink : Design.Theme.text
                            opacity: day.inMonth || day.selected ? 1 : 0.4
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        Rectangle {
                            width: 4
                            height: 4
                            radius: 2
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 3
                            color: day.isToday ? Design.Theme.ink : Design.Theme.accent
                            visible: root.hasEvents(day.dateValue)
                        }
                    }
                }
            }
            Column {
                Layout.fillWidth: true
                Layout.topMargin: Design.Metrics.space8
                visible: !root.agenda || root.events.length > 0
                Repeater {
                    model: root.events
                    // An event does nothing when the user presses it, so it is no button.
                    Item {
                        id: event
                        objectName: "calendarEvent"
                        required property var modelData
                        width: parent.width
                        implicitHeight: Design.Metrics.listRowHeight
                        Accessible.role: Accessible.ListItem
                        Accessible.name: [modelData.title, modelData.time, modelData.detail].filter(part => part).join(", ")
                        HoverHandler {
                            id: eventHover
                        }
                        PlainToolTip {
                            objectName: "calendarEventTip"
                            shown: eventHover.hovered
                            text: event.modelData.detail ?? ""
                        }
                        Design.Icon {
                            id: eventIcon
                            x: Design.Metrics.padRow
                            anchors.verticalCenter: parent.verticalCenter
                            name: "clock"
                            color: Design.Theme.muted
                        }
                        Text {
                            anchors.left: eventIcon.right
                            anchors.leftMargin: Design.Metrics.space12
                            anchors.right: eventTime.left
                            anchors.rightMargin: Design.Metrics.space8
                            anchors.verticalCenter: parent.verticalCenter
                            text: event.modelData.title
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: Design.Theme.text
                            font.family: Design.Metrics.fontUi
                            font.pixelSize: Design.Metrics.textRow
                            font.weight: Design.Metrics.weightBody
                            Accessible.ignored: true
                        }
                        Text {
                            id: eventTime
                            anchors.right: parent.right
                            anchors.rightMargin: Design.Metrics.space10
                            anchors.verticalCenter: parent.verticalCenter
                            text: event.modelData.time ?? ""
                            textFormat: Text.PlainText
                            color: Design.Theme.muted
                            font.family: Design.Metrics.fontMono
                            font.pixelSize: Design.Metrics.textLabel
                            font.weight: Design.Metrics.weightBody
                            Accessible.ignored: true
                        }
                    }
                }
                Design.PushButton {
                    objectName: "calendarAddAccount"
                    visible: !root.agenda
                    width: Math.min(implicitWidth, parent.width)
                    flat: true
                    text: qsTr("Add a calendar")
                    font.pixelSize: Design.Metrics.textBody
                    onClicked: root.addCalendarRequested()
                }
            }
        }
    }
}
