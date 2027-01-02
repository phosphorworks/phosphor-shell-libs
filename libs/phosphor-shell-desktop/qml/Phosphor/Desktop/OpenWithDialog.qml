// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import "texts.js" as Texts

// "Open with", "Other app". `apps` has all apps. picked() gives the app, and with `always` it is also the new default
// app of `mimeType`. For files of two types, it is empty. Then, and for a file of
// an unknown type, there is no switch.
//
// Several files of one type have one dialog. For files of several types, the app shows one dialog for each type.
AppPickerDialog {
    // The name of the one file.
    property string label
    property int count: 1
    property string mimeType
    // The name of the type in the language of the user. Empty for a type that has no name.
    property string typeText

    title: Texts.fill(qsTr("Open %1 with"), count === 1 ? label : Texts.items(count))
    acceptText: qsTr("Open")
    alwaysText: {
        if (mimeType === "" || mimeType === "application/octet-stream")
            return "";

        if (mimeType === "text/plain")
            return qsTr("Always use this app for text files");

        // The type of a link has no name. It is not a text for the user.
        if (mimeType.startsWith("x-scheme-handler/")) {
            switch (mimeType.slice("x-scheme-handler/".length)) {
            case "http":
            case "https":
                return qsTr("Always use this app for web pages");
            case "mailto":
                return qsTr("Always use this app for email links");
            default:
                return qsTr("Always use this app for this type of link");
            }
        }
        return typeText === "" ? qsTr("Always use this app for this type of file") : Texts.fill(qsTr("Always use this app for the type \"%1\""), typeText);
    }
}
