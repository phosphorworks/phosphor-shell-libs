// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Shell

// The time. The date is in the tooltip and in the calendar that the chip opens.
Design.BarChip {
    id: root

    property bool expanded: false
    readonly property string timeText: String(clock.hours).padStart(2, "0") + ":" + String(clock.minutes).padStart(2, "0")
    readonly property string dateText: clock.date.toLocaleDateString(Qt.locale(), Locale.LongFormat)

    signal activated

    text: qsTr("Calendar, %1, %2").arg(timeText).arg(dateText)
    label: timeText
    active: expanded
    onClicked: activated()

    SystemClock {
        id: clock

        precision: SystemClock.Minutes
    }

    BarTip {
        parent: root
        shown: root.hovered && !root.active
        text: root.dateText
    }
}
