// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// The page of a setting that can end by itself: a switch, and the times. A
// press on a time turns the setting on. The host has the state, and the page
// asks with its signals.
QuickDetailFrame {
    id: root

    property bool on: false
    // When the setting ends. An invalid date is no end.
    property date until
    // The time that the user picked: "30", "60" or "120" minutes, "tomorrow", or "always" for no end. The
    // page shows another one, for example from a command, in a row of its own.
    property string choice: "always"
    property bool offersTomorrow: false
    // The switch turns the setting on with no end.
    signal toggled(bool on)
    signal picked(string choice)

    readonly property string _end: on && !isNaN(until.getTime()) ? Qt.formatTime(until, "HH:mm") : ""
    readonly property var _choices: [
        {
            choice: "30",
            text: i18n("30 minutes")
        },
        {
            choice: "60",
            text: i18n("1 hour")
        },
        {
            choice: "120",
            text: i18n("2 hours")
        },
        {
            choice: "tomorrow",
            text: i18n("Until tomorrow")
        },
        {
            choice: "always",
            text: i18n("Until I turn it off")
        }
    ].filter(entry => entry.choice !== "tomorrow" || root.offersTomorrow)

    headerAction: Component {
        DetailSwitch {
            objectName: "timedToggle"
            on: root.on
            Accessible.name: root.title
            onClicked: root.toggled(!on)
        }
    }

    Column {
        width: parent.width
        Accessible.role: Accessible.Grouping
        Accessible.name: root.title

        // An end that no row below gives. A press on it changes nothing.
        PanelRow {
            id: other

            objectName: "timedChoice-other"
            visible: root._end !== "" && !root._choices.some(entry => entry.choice === root.choice)
            text: i18n("Until %1").arg(root._end)
            radio: true
            selected: true
            Keys.onDownPressed: event => {
                times.itemAt(0).forceActiveFocus(Qt.TabFocusReason);
                event.accepted = true;
            }
        }
        Repeater {
            id: times

            model: root._choices

            PanelRow {
                required property var modelData
                required property int index

                objectName: "timedChoice-" + modelData.choice
                text: modelData.text
                value: selected && root._end !== "" ? i18n("Ends %1").arg(root._end) : ""
                radio: true
                selected: root.on && root.choice === modelData.choice
                onClicked: root.picked(modelData.choice)
                Keys.onUpPressed: event => {
                    const above = index > 0 ? times.itemAt(index - 1) : other.visible ? other : null;
                    if (above)
                        above.forceActiveFocus(Qt.BacktabFocusReason);
                    event.accepted = true;
                }
                Keys.onDownPressed: event => {
                    if (index + 1 < times.count)
                        times.itemAt(index + 1).forceActiveFocus(Qt.TabFocusReason);
                    event.accepted = true;
                }
            }
        }
    }
}
