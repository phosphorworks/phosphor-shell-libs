// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import Phosphor.Design
import "texts.js" as Texts

// The question before an app link starts for the first time. `info` is what the app read from the file: `displayName`,
// `commandText`, `workingFolder`, `isInTerminal`, `hasFaultyLine`, `token` and `actions`, each with `name`,
// `commandText` and `hasFaultyLine`, as AppLinkInfo of phosphor-service-files.
//
// It shows the whole command and that of each action, because the user allows them all. allowRequested() has the token
// of what the dialog shows, so the app allows nothing else. Return and Escape do not allow it, unless the button for it
// has the keyboard. The file selects the names, so they are in quotes, and a long one is cut. A cut
// name of an action has no second quote. A command is never cut.
//
// When the card does not fit, only the rows scroll.
DesktopDialog {
    id: root

    property var info: null
    // The folder row shows only for another folder than this one.
    property string homeFolder
    // False when the list of the allowed apps cannot be used. Then nothing can be allowed.
    property bool storeUsable: true
    // The room on the monitor.
    property real maximumHeight: (parent?.height ?? 10000) - 2 * Metrics.space32

    // The exact value of `info.token`, which is bytes.
    signal allowRequested(var token)

    readonly property var _actions: Array.from(info?.actions ?? [])
    readonly property bool _isFaulty: info?.hasFaultyLine === true || _actions.some(action => action.hasFaultyLine === true)
    // A screen reader reads all of a name before the command, so the names have a limit.
    readonly property var _rows: {
        if (!info)
            return [];
        const rows = [[qsTr("Command"), info.commandText, true]];
        if (info.workingFolder && info.workingFolder !== homeFolder)
            rows.push([qsTr("Folder"), info.workingFolder, true]);
        if (info.isInTerminal === true)
            rows.push([qsTr("Terminal"), qsTr("Opens in a terminal"), false]);
        return rows.concat(_actions.map(action => [Texts.fill(qsTr("Action %1"), Texts.quoted(action.name, 200)), action.commandText, true]));
    }

    width: storeUsable ? 460 : 420
    title: Texts.fill(storeUsable ? qsTr("Allow %1 to start?") : qsTr("%1 cannot start"), Texts.quoted(name.elidedText))
    text: storeUsable ? qsTr("This file can run a command on your computer. Allow it only if you trust its source.") : qsTr("The list of allowed apps cannot be read. Nothing started.")
    acceptText: storeUsable ? qsTr("Allow and start") : ""
    rejectText: storeUsable ? qsTr("Cancel") : qsTr("Close")
    onAccepted: if (_isCalm && info && storeUsable)
        allowRequested(info.token)
    onInfoChanged: {
        list.toTop();
        _ask();
    }
    onStoreUsableChanged: _ask()

    TitleName {
        id: name

        text: root.info?.displayName ?? ""
    }

    InlineMessage {
        width: parent.width
        visible: root.storeUsable && root._isFaulty
        kind: "warning"
        text: qsTr("The command in this file has a mistake. Exactly the text below starts.")
    }

    FactList {
        id: list

        width: parent.width
        visible: root.storeUsable
        card: root
        maximumHeight: root.maximumHeight
        rows: root._rows
        listName: qsTr("What starts")
    }
}
