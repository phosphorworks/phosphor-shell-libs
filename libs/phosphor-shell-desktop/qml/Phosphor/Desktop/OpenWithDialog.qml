// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import "texts.js" as Texts

// "Open with", "Other app". `apps` has all apps. picked() gives the app, and with `always` it is also the new default
// app of `mimeType`. For files of two types, it is empty. Then, and for a file of
// an unknown type, there is no switch.
AppPickerDialog {
    // The name of the file.
    property string label
    property string mimeType
    // The name of the type in the language of the user.
    property string typeText

    title: Texts.fill(qsTr("Open %1 with"), label)
    acceptText: qsTr("Open")
    alwaysText: ["", "application/octet-stream"].includes(mimeType) ? "" : mimeType === "text/plain" ? qsTr("Always use this app for text files") : Texts.fill(qsTr("Always use this app for the type \"%1\""), typeText !== "" ? typeText : mimeType)
}
