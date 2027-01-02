// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import Phosphor.Design
import "focus.js" as Focus
import "propertytexts.js" as Texts

// The properties of the selected icons. The app reads `facts`, and a row shows only for a value that is there. Each
// text must be safe to show.
//
//   label          the name, for one icon
//   kind           a value of IconKind
//   folder         the path of its folder
//   path           the path of the file, for a link to an app or to a location
//   typeText       the name of the type of a file, in the language of the user
//   linkTarget     where a symbolic link leads
//   url            the address of a link to a location
//   size           in bytes. Give only a complete one.
//   modified       the time in nanoseconds since 1970
//   pictureWidth, pictureHeight
//                  the size of a picture in pixels
//   canRead, canChange
//                  what the user can do with the file
//   commandText    the command of a link to an app
//   mayLaunch      the user allowed it to start. Without this value, there is no switch.
//   items          how many entries the trash has
//   count, folders, files
//                  for several icons: how many there are, and how many of them are folders and files
//
// `previewPath` is the exact path of a picture, for its content.
//
// The switch only asks. After launchingRequested(true), the app shows AllowLaunchDialog, because the user must see all
// that the link starts. The switch changes when `mayLaunch` changes.
DesktopDialog {
    id: root

    property var facts: null
    property string previewPath
    // The room on the monitor.
    property real maximumHeight: (parent?.height ?? 10000) - 2 * Metrics.space32

    signal launchingRequested(bool allow)

    readonly property int _kind: facts?.kind ?? IconKind.File
    readonly property bool _isSeveral: (facts?.count ?? 1) > 1
    readonly property string _kindText: {
        if (facts?.linkTarget)
            return qsTr("Link");
        switch (_kind) {
        case IconKind.Folder:
            return qsTr("Folder");
        case IconKind.AppLink:
            return qsTr("Link to an app");
        case IconKind.LocationLink:
            return qsTr("Link to a location");
        case IconKind.Trash:
            return qsTr("Trash");
        default:
            return facts?.typeText || qsTr("File");
        }
    }

    width: 440
    title: _isSeveral ? qsTr("%n selected", "", facts.count) : name.elidedText
    defaultAnswer: "accept"
    acceptText: qsTr("Close")
    rejectText: ""

    TitleName {
        id: name

        text: root.facts?.label ?? ""
    }

    Artwork {
        objectName: "preview"
        width: parent.width
        height: 150
        // On a low monitor, the rows are more important.
        visible: root.previewPath.startsWith("/") && root.maximumHeight >= 3 * height
        // The fragment is not a part of the path. It makes a new URL for a new content.
        source: root.previewPath.startsWith("/") ? "file://" + root.previewPath.split("/").map(encodeURIComponent).join("/") + "#" + (root.facts?.modified ?? 0) : ""
        icon: "image"
        tone: Theme.muted
        radius: Metrics.radiusCard
        Accessible.ignored: true
    }

    FactList {
        width: parent.width
        card: root
        maximumHeight: root.maximumHeight
        rows: !root.facts ? [] : root._isSeveral ? Texts.severalRows(root.facts) : Texts.oneRows(root.facts, root._kindText)
        listName: qsTr("Properties")

        SwitchRow {
            id: launching

            visible: root._kind === IconKind.AppLink && !root._isSeveral && typeof root.facts?.mayLaunch === "boolean"
            label: qsTr("Allow launching")
            checked: root.facts?.mayLaunch === true
            onVisibleChanged: {
                const holder = Focus.holder(launching);
                if (!visible && holder !== null)
                    root._takeKeyboard(holder);
            }
            onToggled: {
                const allow = checked;
                checked = Qt.binding(() => root.facts?.mayLaunch === true);
                // The second click of a double click would ask for the opposite.
                if (root._isNewPress())
                    root.launchingRequested(allow);
            }
        }
    }
}
