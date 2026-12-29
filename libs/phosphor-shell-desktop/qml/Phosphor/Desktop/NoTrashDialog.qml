// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import "texts.js" as Texts

// Tells that icons cannot go to the trash, because their disk has none. Nothing changed, and there is no way from here
// to delete them. accepted() closes it.
DesktopDialog {
    // The one icon.
    property string label
    property bool isFolder: false
    property int count: 1

    title: count === 1 ? Texts.fill(qsTr("%1 cannot go to the trash"), label) : qsTr("%n items cannot go to the trash", "", count)
    text: count !== 1 ? qsTr("This disk has no trash. The items are still on the desktop.") : isFolder ? qsTr("This disk has no trash. The folder is still on the desktop.") : qsTr("This disk has no trash. The file is still on the desktop.")
    defaultAnswer: "accept"
    acceptText: qsTr("Close")
    rejectText: ""
}
