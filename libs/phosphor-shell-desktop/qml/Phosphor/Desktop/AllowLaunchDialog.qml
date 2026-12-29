// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import QtQuick.Templates as T
import Phosphor.Design
import Phosphor.Style as Style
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
// When the card does not fit, only the rows scroll. They are then a stop for Tab, and the arrow keys, Page Up, Page
// Down, Home and End scroll them.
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
    // The height of all but the rows.
    property real _rest: 0

    function _measure(): void {
        _rest = implicitHeight - frame.height;
    }

    width: storeUsable ? 460 : 420
    title: Texts.fill(storeUsable ? qsTr("Allow %1 to start?") : qsTr("%1 cannot start"), Texts.quoted(name.elidedText))
    text: storeUsable ? qsTr("This file can run a command on your computer. Allow it only if you trust its source.") : qsTr("The list of allowed apps cannot be read. Nothing started.")
    acceptText: storeUsable ? qsTr("Allow and start") : ""
    rejectText: storeUsable ? qsTr("Cancel") : qsTr("Close")
    onAccepted: if (_isCalm && info && storeUsable)
        allowRequested(info.token)
    onInfoChanged: {
        view.contentY = 0;
        _ask();
    }
    onStoreUsableChanged: _ask()
    onImplicitHeightChanged: _measure()
    Component.onCompleted: _measure()

    // The width of about two lines. The name comes from the file, and it must not push the command away.
    TextMetrics {
        id: name

        text: root.info?.displayName ?? ""
        font.family: Metrics.fontUi
        font.pixelSize: Metrics.textHeading
        font.weight: Metrics.weightStrong
        elide: Qt.ElideRight
        elideWidth: 600
    }

    InlineMessage {
        width: parent.width
        visible: root.storeUsable && root._isFaulty
        kind: "warning"
        text: qsTr("The command in this file has a mistake. Exactly the text below starts.")
    }

    Rectangle {
        id: frame

        width: parent.width
        height: Math.min(group.height, Math.max(Metrics.rowHeight, root.maximumHeight - root._rest))
        visible: root.storeUsable
        radius: Metrics.radiusCard
        color: Theme.card

        Flickable {
            id: view

            readonly property bool _scrolls: contentHeight > height

            function _scroll(by: real): void {
                contentY = Math.max(0, Math.min(contentHeight - height, contentY + by));
            }

            objectName: "rows"
            anchors.fill: parent
            contentHeight: group.height
            interactive: _scrolls
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: _scrolls
            Accessible.role: Accessible.List
            Accessible.name: qsTr("What starts")
            Keys.onPressed: event => {
                const page = Math.max(Metrics.rowHeight, height - Metrics.rowHeight);
                const steps = {
                    [Qt.Key_Up]: -Metrics.rowHeight,
                    [Qt.Key_Down]: Metrics.rowHeight,
                    [Qt.Key_PageUp]: -page,
                    [Qt.Key_PageDown]: page,
                    [Qt.Key_Home]: -contentHeight,
                    [Qt.Key_End]: contentHeight
                };
                if (steps[event.key] === undefined)
                    return;
                _scroll(steps[event.key]);
                event.accepted = true;
            }

            T.ScrollBar.vertical: Style.ScrollBar {
                objectName: "bar"
                policy: view._scrolls ? T.ScrollBar.AlwaysOn : T.ScrollBar.AlwaysOff
            }

            SettingGroup {
                id: group

                width: view.width
                color: "transparent"

                Repeater {
                    model: root._rows

                    FactRow {
                        required property var modelData

                        label: modelData[0]
                        value: modelData[1]
                        exact: modelData[2]
                    }
                }
            }
        }

        FocusRing {
            objectName: "rowsRing"
            around: Metrics.radiusCard
            visible: view.activeFocus
        }
    }
}
