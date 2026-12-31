// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// What a release of dragged files does, as a sentence. Each such sentence is made here.
.pragma library
.import "texts.js" as Texts

// The sentence with "%1" for the files and "%2" for the folder. Empty when a release copies and moves nothing.
// `action` is a value of DropAction, and `actions` is DropAction itself, which a script does not know.
function template(action, actions) {
    switch (action) {
    case actions.CopyToDesktop:
        return qsTr("Copy %1 to the desktop");
    case actions.MoveToDesktop:
        return qsTr("Move %1 to the desktop");
    case actions.MoveToFolder:
        return qsTr("Move %1 to %2");
    case actions.CopyToFolder:
        return qsTr("Copy %1 to %2");
    case actions.MoveToTrash:
        return qsTr("Move %1 to the trash");
    // The words of the menu entry "Remove from desktop".
    case actions.RemoveLinks:
        return qsTr("Remove %1 from desktop");
    default:
        return "";
    }
}

function fill(sentence, what, where) {
    return Texts.fill(sentence, what, where);
}

function items(count) {
    return Texts.items(count);
}
