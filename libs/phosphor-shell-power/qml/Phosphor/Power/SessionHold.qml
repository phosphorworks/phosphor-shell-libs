// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// The dialog when an app or a program of the system holds an action that ends the session.
//
// `action` is the ID of the row in PowerMenu: "logout", "reboot" or "poweroff". `holders` has a `name` and a `reason`
// for each app or program that holds it. Both can be empty. `system` is true for a program of the system.
//
// The title names the first holder and counts the others, and the reason below is of the first one. So the host gives
// them in this order: programs of the system, then apps, and in each group those with a reason first. A name has at
// most 60 characters and a reason at most 200, both on one line. The title wraps and is never cut.
//
// Cancel is the safe answer. Return and Escape take it. Call `forceActiveFocus()` when the dialog shows.
Design.DialogCard {
    id: root

    property string action: "logout"
    property var holders: []

    // An app chooses its name and its reason freely. A character that changes the direction of the text or that does not
    // show could make the message say something else, so it goes. U+200C and U+200D join letters and stay inside a word.
    function _short(text: string, most: int): string {
        const shown = text.replace(/[\u0000-\u0008\u000E-\u001F\u007F-\u009F\u00AD\u034F\u061C\u115F\u1160\u180E\u200B\u200E\u200F\u202A-\u202E\u2060-\u206F\u3164\uFFA0]|\uDB40[\uDC00-\uDC7F]/g, "");
        const line = shown.replace(/\s+/g, " ").replace(/^[ \u200C\u200D]+|[ \u200C\u200D]+$/g, "");
        // Array.from() would cut a letter of two units into halves.
        const letters = line.match(/[\uD800-\uDBFF][\uDC00-\uDFFF]|[^]/g) ?? [];
        return letters.length > most ? letters.slice(0, most - 1).join("").trim() + "…" : line;
    }
    // Keeps the direction of a name inside the name. A literal of these characters gives a compiler warning.
    function _isolated(name: string): string {
        return name ? String.fromCharCode(0x2068) + name + String.fromCharCode(0x2069) : "";
    }

    readonly property string _reason: root._short(root.holders[0]?.reason ?? "", 200)
    readonly property bool _several: root.holders.length > 1
    // A program of the system has no work of the user, and a reason can tell something else.
    readonly property bool _isUnsavedWork: root.holders.every(holder => !holder.system && !root._short(holder.reason ?? "", 200))
    readonly property string _who: {
        const first = root.holders[0];
        const name = root._isolated(root._short(first?.name ?? "", 60)) || (first?.system ? qsTr("A program") : qsTr("An app"));
        const more = root.holders.length - 1;
        if (more < 1)
            return name;
        // The name goes in last, because it can have a "%1" of its own.
        if (root.holders.slice(1).some(holder => holder.system))
            return (more === 1 ? qsTr("%1 and 1 other") : qsTr("%1 and %n others", "", more)).arg(name);
        return (more === 1 ? qsTr("%1 and 1 more app") : qsTr("%1 and %n more apps", "", more)).arg(name);
    }

    width: 380
    color: Design.Theme.shellSurface
    title: {
        if (root._isUnsavedWork)
            return (root._several ? qsTr("%1 have unsaved work") : qsTr("%1 has unsaved work")).arg(root._who);
        switch (root.action) {
        case "reboot":
            return (root._several ? qsTr("%1 are blocking the restart") : qsTr("%1 is blocking the restart")).arg(root._who);
        case "poweroff":
            return (root._several ? qsTr("%1 are blocking the shutdown") : qsTr("%1 is blocking the shutdown")).arg(root._who);
        }
        return (root._several ? qsTr("%1 are blocking the logout") : qsTr("%1 is blocking the logout")).arg(root._who);
    }
    text: root._reason
    defaultAnswer: "reject"
    acceptText: {
        switch (root.action) {
        case "reboot":
            return qsTr("Restart anyway");
        case "poweroff":
            return qsTr("Shut down anyway");
        }
        return qsTr("Log out anyway");
    }

    // The card has the keyboard when it opens, so a screen reader does not read the buttons.
    Accessible.description: (root.text ? root.text.replace(/[.!?…]?$/, end => end || ".") + " " : "") + qsTr("Press Return to cancel.")
}
