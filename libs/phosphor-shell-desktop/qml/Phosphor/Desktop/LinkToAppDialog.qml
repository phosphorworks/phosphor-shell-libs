// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// "New", "Link to an app". `apps` has all apps. picked() gives the app that gets a link. It
// comes one time, so a second press makes no second link. The app then closes the dialog.

AppPickerDialog {
    title: qsTr("Link to an app")
    acceptText: qsTr("Add")
    onPicked: acceptEnabled = false
}
