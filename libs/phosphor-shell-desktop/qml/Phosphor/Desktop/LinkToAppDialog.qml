// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// "New", "Link to an app". `apps` has all apps. picked() gives the app that gets a link. The dialog then waits, so a
// second press makes no second link. The app closes it when the link is there, or calls showProblem().

AppPickerDialog {
    id: root

    property bool _waits: false

    // There is no link. The dialog has no field for a cause, so FileTasks tells each one, and "Add" works again.
    function showProblem(problem: string): void {
        _waits = false;
    }

    title: qsTr("Link to an app")
    acceptText: qsTr("Add")
    acceptEnabled: _current >= 0 && !_waits
    onPicked: _waits = true
}
