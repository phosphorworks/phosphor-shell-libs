// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The texts of a copy, a move or a new link from plain values. Each sentence about its end is made here.
.pragma library
.import "texts.js" as Texts

// A new link is a task only when it failed.
function isOver(task) {
    return task.isEnded === true || !!task.link;
}

function transferTitle(task) {
    if (task.link)
        return task.link === "app" ? qsTr("Link to an app") : qsTr("Link to a location");
    const what = (task.count ?? 1) === 1 ? task.label ?? "" : Texts.items(task.count);
    if (task.place)
        return Texts.fill(task.isMove ? qsTr("Move %1 to %2") : qsTr("Copy %1 to %2"), what, task.place);
    return Texts.fill(task.isMove ? qsTr("Move %1 to the desktop") : qsTr("Copy %1 to the desktop"), what);
}

function _cause(cause) {
    switch (cause) {
    case "canceled":
        return "";
    case "diskFull":
        return qsTr("The disk is full.");
    case "readOnlyDisk":
        return qsTr("The disk is read-only.");
    case "noPermission":
        return qsTr("You do not have permission.");
    case "changed":
        return qsTr("Another program changed the files.");
    case "missing":
        return qsTr("The original does not exist.");
    case "intoItself":
        return qsTr("A folder cannot go into itself.");
    case "insideReplaced":
        return qsTr("A file cannot replace the folder that it is in.");
    case "specialFile":
        return qsTr("A pipe, a socket or a device cannot be copied.");
    case "otherMount":
        return qsTr("Another disk is mounted in the folder.");
    case "tooLarge":
        return qsTr("The file is too large for the disk.");
    case "invalidName":
        return qsTr("The disk does not accept the name.");
    case "notSupported":
        return qsTr("The disk has no safe way to do this.");
    case "folderUnusable":
        return qsTr("The folder is not available.");
    default:
        return qsTr("An error occurred.");
    }
}

// A second try gives the same error, or the user stopped the task. The others can go away.
const _notAgain = ["canceled", "missing", "intoItself", "insideReplaced", "specialFile", "otherMount", "tooLarge", "invalidName", "notSupported"];

// A move to another disk whose original is still there.
function _keptText(task, failure) {
    const text = _originalText(task, failure);
    return failure.hiddenRest ? text + " " + qsTr("A part of the original has a hidden name now.") : text;
}

function _originalText(task, failure) {
    const name = failure.label ?? "";
    if (failure.originalHasMore)
        return Texts.fill(qsTr("The original %1 has only a part of its files. Check the copy before you delete the original."), name);
    if (failure.original === "part")
        return task.place ? Texts.fill(qsTr("The original %1 has only a part of its files. The complete one is in %2."), name, task.place) : Texts.fill(qsTr("The original %1 has only a part of its files. The complete one is on the desktop."), name);
    return task.place ? Texts.fill(qsTr("%1 is in %2. The original was not deleted."), name, task.place) : Texts.fill(qsTr("%1 is on the desktop. The original was not deleted."), name);
}

function _failures(task) {
    return Array.from(task.failures ?? []);
}

function _isKept(failure) {
    return !!failure.original || failure.originalHasMore === true;
}

// The originals that are still there, and first those that the user must look at. They are news also after a stop by
// the user, because the copy was complete by then, and the user has the entry two times.
function _kept(task) {
    const rank = failure => failure.originalHasMore === true ? 0 : failure.original === "part" ? 1 : failure.hiddenRest ? 2 : 3;
    return _failures(task).filter(_isKept).sort((a, b) => rank(a) - rank(b));
}

function _oneText(task, failure) {
    const parts = [_cause(failure.cause), Texts.fill(task.isMove ? qsTr("%1 is not moved.") : qsTr("%1 is not copied."), failure.label ?? "")];
    if (failure.hiddenRest)
        parts.push(task.place ? Texts.fill(qsTr("A hidden part of it stays in %1."), task.place) : qsTr("A hidden part of it stays on the desktop."));
    return parts.filter(part => part !== "").join(" ");
}

function _countText(task) {
    // An entry whose copy is not sure is one of `done`, but the card must not say that it is there.
    const done = Math.max(0, (task.done ?? 0) - _failures(task).filter(failure => failure.originalHasMore === true).length);
    if (task.place)
        return Texts.fill(done === 1 ? qsTr("%1 of %2 items is in %3.") : qsTr("%1 of %2 items are in %3."), done, task.count, task.place);
    return Texts.fill(done === 1 ? qsTr("%1 of %2 items is on the desktop.") : qsTr("%1 of %2 items are on the desktop."), done, task.count);
}

function _linkText(cause, name) {
    return cause === "" ? "" : cause + " " + Texts.fill(qsTr("The link to %1 is not made."), name);
}

// What the user must know after the end. Empty when all is well, also after a stop that left nothing behind.
function transferEnd(task) {
    if (task.link)
        return _linkText(_cause(task.cause), task.label ?? "");
    const kept = _kept(task);
    const missed = _failures(task).filter(failure => !_isKept(failure));
    if ((task.count ?? 1) === 1) {
        if (kept.length > 0)
            return _keptText(task, kept[0]);
        const failure = missed.find(entry => entry.cause !== "canceled" || entry.hiddenRest);
        return failure ? _oneText(task, failure) : "";
    }
    const parts = [];
    const first = missed.find(failure => failure.cause !== "canceled");
    if (first)
        parts.push(_cause(first.cause), _countText(task));
    for (const failure of missed.filter(entry => entry.hiddenRest))
        parts.push(task.place ? Texts.fill(qsTr("A hidden part of %1 stays in %2."), failure.label ?? "", task.place) : Texts.fill(qsTr("A hidden part of %1 stays on the desktop."), failure.label ?? ""));
    const most = 3;
    for (const failure of kept.slice(0, most))
        parts.push(_keptText(task, failure));
    const more = kept.length - most;
    if (more > 0)
        parts.push(more === 1 ? qsTr("1 more original is still there.") : qsTr("%n more originals are still there.", "", more));
    return parts.join(" ");
}

// The names for a second try: only what failed, and never an entry whose copy is complete.
function retryNames(task) {
    return _failures(task).filter(failure => !_isKept(failure) && !_notAgain.includes(failure.cause)).map(failure => failure.fileName);
}
