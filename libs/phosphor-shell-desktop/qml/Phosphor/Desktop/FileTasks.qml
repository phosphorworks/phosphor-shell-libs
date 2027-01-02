// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import Phosphor.Design
import "focus.js" as Focus
import "transfertexts.js" as Texts

// The copies, the moves and the new archives of the desktop, and what failed of the new folders, files and links, the
// renames, undos and opens, the moves to the trash, the emptied trash, the wallpaper and the choices about an app, as a
// card at the place of the notifications. It takes no keyboard focus when it shows. A task shows while it runs, and
// after its end only when it has something to tell.
//
// After a row comes, goes, moves, ends or starts again, the buttons wait for the time of a double click. Thus the
// second click does not stop the task that is there now, and does not close a message that the user did not read.
//
// The order of `tasks` must be stable, because a row that moves holds the buttons again. Each one has:
//
//   id             the number or the text for the signals
//   isMove         a move, and not a copy
//   count, label   how many entries it has, and the name of the one entry
//   place          the name of the target folder. Empty for the desktop.
//   current, value, rate
//                  the file that the work is at, the part from 0 to 1, or below 0 while the files are counted, and
//                  the speed
//   isEnded        the task is over
//   done           after the end: how many entries have a name in the target folder, with those that have
//                  `originalHasMore`, and those that have both `originalCanBeThere` and `isIncomplete`
//   failures       after the end, each one with:
//     fileName     the name as the app gave it, for a second try
//     label        the name, safe to show
//     newLabel     the name of the new one, safe to show, when it is not the same, for example with a number
//     cause        "diskFull", "readOnlyDisk", "noPermission", "changed", "missing", "intoItself", "insideReplaced",
//                  "trashInReplaced", "needsReplaced", "noTrash", "specialFile", "otherMount", "tooLarge",
//                  "invalidName", "notSupported", "folderUnusable", "other", or "canceled" for a stop by the user
//     original     the copy was complete, and this is left of the original: "whole", "part" or "gone"
//     originalHasMore
//                  nobody knows if the copy has all that is left of that original, or if the copy is still there
//     originalCanBeThere
//                  with "gone": the disk did not show if the original is gone
//     isOriginalHidden
//                  with `originalCanBeThere`: the original, or a file in it, has a hidden name now
//     isIncomplete with "gone": nobody knows if the copy has all of the original
//     hasWriteError
//                  the disk of the new one reported an error at the last write, so a part of it can be lost
//     hiddenRest   the hidden name of a part that could not be removed: of a copy that got no name, or of an
//                  original whose copy was complete. With "gone", it is the only name of the copy.
//     targetFolder "moved", "deleted" or "notFound" when the target folder is not at its place any more. Else empty.
//     oldInTrash   the file with the name `label` that this one had to replace: "seen" when it was seen in the trash
//                  after the failure, "maybe" when nobody could look there, "gone" when it is not there any more.
//                  Else empty.
//
// A new archive has `id`, `count`, `label`, `current`, `value`, `rate` and `isEnded` as above, and these values:
//
//   archive        the name that the app asked for, such as "Projects.zip", safe to show. The file can get a number.
//   cause          after the end: as in `failures`, or "nameNotPackable". Empty for a good end.
//   refusedLabel   with "nameNotPackable": the name that no archive can hold, safe to show
//   newLabel       the disk did not show if the complete archive is there. Its name, safe to show. Else empty.
//   hiddenRest     the hidden name of a part that could not be removed
//   targetFolder   as in `failures`, for the desktop folder
//   fileNames      the names of all items as the app gave them, for a second try
//
// A new link that failed has only these values. The app removes the task when the user asks for the link again:
//
//   id             as above, and another one for each try
//   link           "app", "location", or "file" for a link to an icon
//   label          the name for the link, safe to show
//   cause          as in `failures`
//
// A new folder or file that failed has only these values:
//
//   id             as above, and another one for each try
//   make           "folder", "textFile" or "template"
//   label          with "template": the name for the new file, safe to show
//   cause          as in `failures`
//   hiddenRest     with "template": the hidden name of a part that could not be removed
//   newLabel       with "template": the disk did not show if the new file is there. Its name, safe to show. Else empty.
//
// A picture that did not become the wallpaper has only these values:
//
//   id             as above, and another one for each try
//   isWallpaper    true
//   label          the name of the picture, safe to show
//   cause          "notShown" when the wallpaper cannot show the file, "missing" when the file is gone, or why the
//                  setting was not saved: "diskFull", "readOnlyDisk", "noPermission" or "other"
//
// A choice about an app that was not saved has only these values:
//
//   id             as above, and another one for each try
//   setting        "defaultApp" for the switch "Always use this app", or "launching" for "Allow launching", after the
//                  user turned it off
//   label          the name of the app, safe to show
//   cause          "diskFull", "readOnlyDisk", "noPermission" or "other"
//
// A move to the trash that failed for at least one item has only these values:
//
//   id             as above
//   isTrash        true
//   count, failed  how many items the user moved, and how many of them are not in the trash
//   label          with one item: its name, safe to show
//   cause          as in `failures`, of the first item that failed. "missing" has the sentence of "changed".
//   unsure         the names of the items that can be in the trash, because the disk did not show it. Safe to show.
//                  `failed` counts them too.
//
// Items on a disk with no trash are not one of these, because `NoTrashDialog` tells them. But an item that can be in
// the trash is always one of these, and its `cause` is "other" when its error is `NoTrash`.
//
// An open of files or a start of an app that failed has only these values:
//
//   id             as above, and another one for each try
//   open           "file", or "app" when the first item that failed is an app link. "terminal" for a terminal in a
//                  folder, which has only `appName`, `cause` and `label` beside it. `label` is then the folder icon, and
//                  empty for the desktop folder itself. "webPage" for a page that a shell opens, which has only `cause`
//                  beside it: "noApp" when no app opens it, or "other".
//   count, failed  how many items the user opened, and how many of them did not open
//   label          the name of the first item that failed, safe to show
//   appName        the app that did not start with this file, safe to show. Empty when it is not known.
//   cause          why the first item failed: "noProgram", "noTerminal", "missing", "targetMissing", "noPermission",
//                  "folderUnusable" or "other". "missing" is for an item that is not in the folder any more, and
//                  "targetMissing" for a link that is there but leads to no file.
//
// An item whose type no app opens is not one of these. The app asks which one to use, and does not count it
// in `failed`.
//
// A rename that failed for at least one item has only these values:
//
//   id             as above
//   isRename       true
//   count, done    how many items the user renamed, and how many of them have a new name
//   label          with one item: its name, safe to show
//   cause          as in `failures`, or "nameTaken" with one item
//
// An undo that failed has only these values:
//
//   id             as above, and another one for each undo that failed
//   undo           what the user wanted to undo: "rename", "move", "trash", "copy", "newFile", "newFolder", "newLink"
//                  or "newArchive"
//   label          the name of the one item, safe to show
//   count, done    for more than one item: how many there are, and how many of them are changed back
//   cause          as in `failures`, of the first item that is not back. "missing" has the sentence of "changed".
//                  "oldMissing" has no sentence: the undo changed nothing, because the replaced file did not come out
//                  of the trash, and `oldInTrash` tells it.
//   inTrash        for one item: "seen" when the item of "trash" was seen in the trash after the failure. "maybe" when
//                  the item of "copy", "newFile" or "newArchive" can be in the trash and nobody can see it. Else empty.
//   partial        for "trash", and for the undo of a "Replace": the names of the items that are back from the trash
//                  with only a part of their files, safe to show.
//                  `done` counts them too, and `cause` is the first one of the other failures.
//   failures       for "copy": the items whose replaced file did not come back, each one with `label` and `oldInTrash`
//   place          for "move": the name of the folder that the move put the items in. Empty for the desktop.
//   failures       for "move": the items for which not all is as it was. Each one has `original`, `originalHasMore`,
//                  `isIncomplete`, `hasWriteError`, `targetFolder` and `oldInTrash` as above. Here "the original"
//                  is the one that the undo takes away. `done` counts each item with `isBack`.
//     isBack       the item is at its old place, with its old name or with another one
//     label        the old name of the item, safe to show
//     newLabel     the name that it has now, safe to show, when it is not the old one
//     oldPlace     the name of the folder that the item goes back to. Empty for the desktop.
//     oldFolder    any value that is the same for items of the same old folder, such as its path. No one sees it.
//     hasHiddenCopy
//                  the item is in its old folder, but only with a hidden name. Without `original`, it is complete.
//     isOriginalHidden
//                  the original, or a file in it, has a hidden name now
//     hiddenRest   the item is not back, but a part of its copy with this hidden name could not be removed
//     originalCanBeThere
//                  with "gone": the disk did not show if that one is gone
//
// A trash that is not empty after "Empty the trash" has only these values:
//
//   id             as above, and another one for each try
//   isEmptyTrash   true
//   count          how many items the user wanted to delete
//   failures       the items that are not deleted. Each one has:
//     label        the name, safe to show
//     cause        as above, or "usedByUndo", which has no sentence: an undo used this file at that moment
//     isInTrash    the item was seen in the trash after the failure
//     isUnsure     nobody knows if the user deleted the item, so it stays
Rectangle {
    id: root

    property var tasks: []

    signal stopped(var id)
    // "Try again". `fileNames` has only what failed. For a new archive, it has all items.
    signal retried(var id, var fileNames)
    signal dismissed(var id)

    property int _calmTime: Application.styleHints.mouseDoubleClickInterval
    readonly property bool _isCalm: !calm.running

    readonly property var _shown: Array.from(tasks ?? []).filter(task => !Texts.isOver(task) || Texts.transferEnd(task) !== "")

    // What a screen reader hears next. A row can come before the card shows, and a screen reader can ignore an item
    // that does not show.
    property var _news: []

    function _announce(): void {
        for (const text of _news.splice(0))
            root.Accessible.announce(text);
    }

    // The rows follow the tasks one by one. A new list would make new buttons 10 times in a second, and the press or
    // the keyboard on one would be lost.
    function _follow(): void {
        const keys = _shown.map(task => String(task.id));
        // The place of a row that goes and that has the keyboard.
        let lost = -1;
        let isInUse = false;
        for (let i = rows.count - 1; i >= 0; --i) {
            if (keys.includes(rows.get(i).key))
                continue;
            const button = Focus.holder(list.itemAt(i));
            if (button !== null) {
                lost = i;
                isInUse = button.activeFocus;
            } else if (i < lost) {
                --lost;
            }
            rows.remove(i);
            calm.restart();
        }
        keys.forEach((key, index) => {
            let from = index;
            while (from < rows.count && rows.get(from).key !== key)
                ++from;
            if (from === index && from < rows.count)
                return;
            if (from === rows.count)
                rows.insert(index, {
                    "key": key
                });
            else
                rows.move(from, index, 1);
            calm.restart();
        });
        if (lost >= 0 && rows.count > 0)
            list.itemAt(Math.min(lost, rows.count - 1)).takeKeyboard(isInUse);
    }

    width: 400
    height: column.height + 2 * Metrics.pad
    visible: rows.count > 0
    radius: Metrics.radiusSurface
    color: Theme.shellSurface
    border.width: Metrics.lineWidth
    border.color: Theme.line

    Accessible.role: Accessible.List
    Accessible.name: qsTr("File tasks")

    on_ShownChanged: _follow()
    Component.onCompleted: _follow()

    ListModel {
        id: rows
    }

    Timer {
        id: calm

        interval: root._calmTime
    }

    // A click on the card is not for the desktop below it.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }

    Column {
        id: column

        x: Metrics.pad
        y: Metrics.pad
        width: parent.width - 2 * Metrics.pad
        spacing: Metrics.space12

        Repeater {
            id: list

            model: rows

            TaskRow {
                required property string key
                readonly property var _task: root._shown.find(task => String(task.id) === key) ?? ({})
                readonly property bool _isOver: Texts.isOver(_task)
                readonly property var _retry: _isOver ? Texts.retryNames(_task) : []

                property bool _isTold: false

                // The card takes no focus, so a screen reader must hear of the end.
                function _tell(): void {
                    if (_isTold === _isOver)
                        return;
                    _isTold = _isOver;
                    calm.restart();
                    if (_isOver) {
                        root._news.push(Texts.transferTitle(_task) + ". " + Texts.transferEnd(_task));
                        Qt.callLater(root._announce);
                    }
                }

                // The button to close is the safe one. When the lost one had only its turn in the card, because another
                // item or window has the keyboard, this one also gets only that.
                function takeKeyboard(isInUse: bool): void {
                    const button = Focus.named(this, "close");
                    if (isInUse)
                        button.forceActiveFocus(Qt.TabFocusReason);
                    else
                        button.focus = true;
                }

                // A button that hides keeps the keyboard.
                on_RetryChanged: {
                    const button = Focus.holder(this);
                    if (_retry.length === 0 && button?.objectName === "action")
                        takeKeyboard(button.activeFocus);
                }
                on_IsOverChanged: _tell()
                Component.onCompleted: _tell()

                width: column.width
                iconName: _task.archive ? "package" : _task.isMove === true ? "folder" : "copy"
                text: Texts.transferTitle(_task)
                status: _isOver ? "failed" : "working"
                value: _task.value ?? -1
                detail: _isOver ? Texts.transferEnd(_task) : value < 0 ? qsTr("Counting the files") : _task.current ?? ""
                rate: _task.rate ?? ""
                actionText: _retry.length > 0 ? qsTr("Try again") : ""
                onStopped: if (root._isCalm)
                    root.stopped(_task.id)
                onActionClicked: if (root._isCalm && _retry.length > 0)
                    root.retried(_task.id, _retry)
                onDismissed: if (root._isCalm)
                    root.dismissed(_task.id)
            }
        }
    }
}
