// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The texts of a copy, a move, a new archive, folder, file or link, a rename or an undo from plain values. Each sentence about
// its end is made here.
.pragma library
.import "texts.js" as Texts

// Each of the others is a task only when something failed.
function isOver(task) {
    return task.isEnded === true || task.isRename === true || task.isEmptyTrash === true || task.isTrash === true || task.isWallpaper === true || !!task.make || !!task.link || !!task.undo || !!task.open || !!task.setting;
}

function transferTitle(task) {
    if (task.link)
        return task.link === "app" ? qsTr("Link to an app") : task.link === "file" ? qsTr("Make a link") : qsTr("Link to a location");
    if (task.make)
        return _makeTitle(task.make);
    if (task.isWallpaper)
        return qsTr("Set as wallpaper");
    if (task.setting)
        return task.setting === "defaultApp" ? qsTr("Always use this app") : qsTr("Allow launching");
    if (task.open)
        return _openTitle(task);
    if (task.isTrash)
        return Texts.fill(qsTr("Move %1 to the trash"), (task.count ?? 1) === 1 ? task.label ?? "" : Texts.items(task.count));
    if (task.isRename)
        return Texts.fill(qsTr("Rename %1"), (task.count ?? 1) === 1 ? task.label ?? "" : Texts.items(task.count));
    if (task.isEmptyTrash)
        return qsTr("Empty the trash");
    if (task.undo)
        return undoTitle(task.undo);
    const what = (task.count ?? 1) === 1 ? task.label ?? "" : Texts.items(task.count);
    if (task.archive)
        return Texts.fill(qsTr("Pack %1 into %2"), what, task.archive);
    if (task.place)
        return Texts.fill(task.isMove ? qsTr("Move %1 to %2") : qsTr("Copy %1 to %2"), what, task.place);
    return Texts.fill(task.isMove ? qsTr("Move %1 to the desktop") : qsTr("Copy %1 to the desktop"), what);
}

// `label` is the name of the item with this cause.
function _cause(cause, label = "") {
    switch (cause) {
    case "canceled":
    case "oldMissing": // the sentence about the old one tells it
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
    case "trashInReplaced":
        return qsTr("This would replace the trash.");
    case "needsReplaced":
        return label ? Texts.fill(qsTr("Another item of this task needs the old %1."), label) : qsTr("Another item of this task needs the old one.");
    case "noTrash":
        return qsTr("The trash of this disk cannot be used.");
    case "specialFile":
        return qsTr("A pipe, a socket or a device cannot be copied.");
    case "otherMount":
        return qsTr("Another disk is mounted in the folder.");
    case "tooLarge":
        return qsTr("The file is too large for the disk.");
    case "invalidName":
        return qsTr("The disk does not accept the name.");
    case "nameTaken":
        return qsTr("The desktop has a file with this name.");
    case "notSupported":
        return qsTr("The disk has no safe way to do this.");
    case "folderUnusable":
        return qsTr("The folder is not available.");
    default:
        return qsTr("An error occurred.");
    }
}

// A second try gives the same error, or the user stopped the task. The others can go away.
const _notAgain = ["canceled", "missing", "intoItself", "insideReplaced", "trashInReplaced", "needsReplaced", "specialFile", "otherMount", "tooLarge", "invalidName", "notSupported", "nameNotPackable"];

// The new one can have a number, when another entry has the name of the original.
function _newName(failure) {
    return failure.newLabel || (failure.label ?? "");
}

// Another value counts as a folder at its place.
function _hasFolderNews(failure) {
    return ["moved", "deleted", "notFound"].includes(failure.targetFolder);
}

// One task has one target folder, so the newest value counts for all of its entries. A new archive has the value itself.
function _targetFolder(task) {
    if (task.archive)
        return _hasFolderNews(task) ? task.targetFolder : "";
    return _failures(task).filter(_hasFolderNews).pop()?.targetFolder ?? "";
}

// With more than one item, "the complete one" does not tell which one it is.
function _isSeveral(task) {
    return (task.count ?? 1) > 1;
}

// The sentence about the folder says all that this cause says. An entry can also have a cause of its own, such as a
// full disk, and the folder moved after it.
function _isFromFolder(task, failure) {
    if (failure.cause === "folderUnusable")
        return _targetFolder(task) !== "";
    return _hasFolderNews(failure) && _cause(failure.cause) === _cause("other");
}

function _isMoved(task) {
    return _targetFolder(task) === "moved";
}

// Deleted, or nobody knows where it is.
function _isAway(task) {
    return ["deleted", "notFound"].includes(_targetFolder(task));
}

function _folderText(task) {
    if (_isAway(task))
        return task.place ? Texts.fill(qsTr("The folder %1 is not available."), task.place) : qsTr("The desktop folder is not available.");
    return task.place ? Texts.fill(qsTr("The folder %1 was moved."), task.place) : qsTr("The desktop folder was moved.");
}

function _hasFolderText(task) {
    return _isMoved(task) || _isAway(task);
}

// The text of an end is a list of sentences. One that comes after the sentence about the folder is from here, such as
// one that says "in it". `_joined()` puts the sentence about the folder before the first of them. `later` is for one with
// others before it, where "it" would not be clear.
function _inIt(text, later = text) {
    return { text, later };
}

function _joined(task, sentences) {
    const place = sentences.findIndex(sentence => typeof sentence !== "string");
    const texts = sentences.map((sentence, index) => typeof sentence === "string" ? sentence : index === place ? sentence.text : sentence.later);
    if (place >= 0)
        texts.splice(place, 0, _folderText(task));
    return texts.filter(text => text !== "").join(" ");
}

// The copy is the only one now. With `hiddenRest`, it has no other name than that. With `isIncomplete`, nobody knows if
// it has all of the original. When the folder is not available, "was in it" promises nothing.
function _goneTexts(task, failure) {
    if (_isUnsure(failure))
        return _unsureTexts(task, failure);
    const name = failure.label ?? "";
    if (_hasFolderText(task)) {
        const isMoved = _isMoved(task);
        const original = Texts.fill(qsTr("The original %1 does not exist any more."), name);
        return [original, _inIt(failure.isIncomplete ? _incompleteInIt(failure, isMoved) : _completeInIt(failure, isMoved))];
    }
    if (failure.isIncomplete) {
        if (failure.hiddenRest)
            return [task.place ? Texts.fill(qsTr("The original %1 does not exist any more. A copy with a hidden name is in %2, but it can be incomplete."), name, task.place) : Texts.fill(qsTr("The original %1 does not exist any more. A copy with a hidden name is on the desktop, but it can be incomplete."), name)];
        return [task.place ? Texts.fill(qsTr("%1 is in %2, but it can be incomplete. The original does not exist any more."), _newName(failure), task.place) : Texts.fill(qsTr("%1 is on the desktop, but it can be incomplete. The original does not exist any more."), _newName(failure))];
    }
    if (failure.hiddenRest)
        return [task.place ? Texts.fill(qsTr("The original %1 does not exist any more. A complete copy with a hidden name is in %2."), name, task.place) : Texts.fill(qsTr("The original %1 does not exist any more. A complete copy with a hidden name is on the desktop."), name)];
    return [task.place ? Texts.fill(qsTr("%1 is in %2. The original does not exist any more."), _newName(failure), task.place) : Texts.fill(qsTr("%1 is on the desktop. The original does not exist any more."), _newName(failure))];
}

function _incompleteInIt(failure, isMoved) {
    const other = failure.newLabel;
    if (failure.hiddenRest)
        return isMoved ? qsTr("A copy with a hidden name is in it, but it can be incomplete.") : qsTr("A copy with a hidden name was in it.");
    if (other)
        return Texts.fill(isMoved ? qsTr("The copy %1 is in it, but it can be incomplete.") : qsTr("The copy %1 was in it."), other);
    return isMoved ? qsTr("The copy is in it, but it can be incomplete.") : qsTr("The copy was in it.");
}

// The disk did not show if the original is gone. With `isIncomplete`, it also did not show that the new one is there
// with all files, so the user must look at both.
function _unsureTexts(task, failure) {
    const texts = _unsurePlaces(task, failure);
    return failure.isOriginalHidden ? texts.concat(qsTr("A part of the original has a hidden name now.")) : texts;
}

function _unsurePlaces(task, failure) {
    const name = failure.label ?? "";
    const check = failure.isIncomplete && !_isAway(task) ? [qsTr("Check both.")] : [];
    if (_hasFolderText(task))
        return [Texts.fill(qsTr("The original %1 can still be there."), name), _inIt(_unsureInIt(failure, _isMoved(task)))].concat(check);
    if (failure.hiddenRest) {
        if (failure.isIncomplete)
            return [task.place ? Texts.fill(qsTr("The original %1 can still be there. A copy with a hidden name can be in %2."), name, task.place) : Texts.fill(qsTr("The original %1 can still be there. A copy with a hidden name can be on the desktop."), name)].concat(check);
        return [task.place ? Texts.fill(qsTr("The original %1 can still be there. A complete copy with a hidden name is in %2."), name, task.place) : Texts.fill(qsTr("The original %1 can still be there. A complete copy with a hidden name is on the desktop."), name)];
    }
    if (failure.isIncomplete)
        return [task.place ? Texts.fill(qsTr("%1 can be in %2. The original can still be there."), _newName(failure), task.place) : Texts.fill(qsTr("%1 can be on the desktop. The original can still be there."), _newName(failure))].concat(check);
    return [task.place ? Texts.fill(qsTr("%1 is in %2. The original can still be there."), _newName(failure), task.place) : Texts.fill(qsTr("%1 is on the desktop. The original can still be there."), _newName(failure))];
}

function _unsureInIt(failure, isMoved) {
    const other = failure.newLabel;
    if (failure.isIncomplete) {
        if (failure.hiddenRest)
            return qsTr("A copy with a hidden name can be in it.");
        return other ? Texts.fill(qsTr("The copy %1 can be in it."), other) : qsTr("The copy can be in it.");
    }
    return _completeInIt(failure, isMoved);
}

function _completeInIt(failure, isMoved) {
    const other = failure.newLabel;
    if (failure.hiddenRest)
        return isMoved ? qsTr("A complete copy with a hidden name is in it.") : qsTr("A complete copy with a hidden name was in it.");
    if (other)
        return Texts.fill(isMoved ? qsTr("The copy %1 is in it.") : qsTr("The copy %1 was in it."), other);
    return isMoved ? qsTr("The copy is in it.") : qsTr("The copy was in it.");
}

// The copy is complete, and the original is still there.
function _keptTexts(task, failure) {
    const texts = failure.originalHasMore ? _doubtTexts(task, failure) : failure.original === "part" ? _completeTexts(task, failure) : _wholeTexts(task, failure);
    if (failure.hiddenRest) {
        // The warning comes last when it is about a folder with a sentence of its own.
        const isWarning = failure.originalHasMore && _hasFolderText(task);
        texts.splice(isWarning ? 1 : texts.length, 0, qsTr("A part of the original has a hidden name now."));
    }
    return texts;
}

function _wholeTexts(task, failure) {
    const name = failure.label ?? "";
    const other = failure.newLabel;
    if (_hasFolderText(task)) {
        const isMoved = _isMoved(task);
        const copy = other ? Texts.fill(isMoved ? qsTr("The copy of %1 is in it, with the name %2.") : qsTr("The copy of %1 was in it, with the name %2."), name, other) : Texts.fill(isMoved ? qsTr("The copy of %1 is in it.") : qsTr("The copy of %1 was in it."), name);
        return [_inIt(copy), qsTr("The original was not deleted.")];
    }
    return [task.place ? Texts.fill(qsTr("%1 is in %2. The original was not deleted."), _newName(failure), task.place) : Texts.fill(qsTr("%1 is on the desktop. The original was not deleted."), _newName(failure))];
}

// Nobody knows if the copy has all that is left of the original.
function _doubtTexts(task, failure) {
    const name = failure.label ?? "";
    const other = failure.newLabel;
    if (!_hasFolderText(task))
        return [other ? Texts.fill(qsTr("The original %1 has only a part of its files. Check %2 before you delete the original."), name, other) : Texts.fill(qsTr("The original %1 has only a part of its files. Check the copy before you delete the original."), name)];
    const original = Texts.fill(qsTr("The original %1 has only a part of its files."), name);
    if (_isMoved(task))
        return [original, other ? _inIt(Texts.fill(qsTr("Check %1 before you delete the original."), other)) : _inIt(qsTr("Check the copy in it before you delete the original."), qsTr("Check the copy before you delete the original."))];
    if (_isSeveral(task))
        return [original, _inIt(other ? Texts.fill(qsTr("The copy of %1 was in it, with the name %2."), name, other) : Texts.fill(qsTr("The copy of %1 was in it."), name))];
    return [original, _inIt(other ? Texts.fill(qsTr("The copy %1 was in it."), other) : qsTr("The copy was in it."))];
}

// The new one is the only one with all files. The user must find it, so its other name counts.
function _completeTexts(task, failure) {
    const name = failure.label ?? "";
    const other = failure.newLabel;
    if (_hasFolderText(task)) {
        const original = Texts.fill(qsTr("The original %1 has only a part of its files."), name);
        const isMoved = _isMoved(task);
        if (_isSeveral(task))
            return [original, _inIt(other ? Texts.fill(isMoved ? qsTr("The complete %1 is in it, with the name %2.") : qsTr("The complete %1 was in it, with the name %2."), name, other) : Texts.fill(isMoved ? qsTr("The complete %1 is in it.") : qsTr("The complete %1 was in it."), name))];
        if (other)
            return [original, _inIt(Texts.fill(isMoved ? qsTr("The complete one is in it, with the name %1.") : qsTr("The complete one was in it, with the name %1."), other))];
        return [original, _inIt(isMoved ? qsTr("The complete one is in it.") : qsTr("The complete one was in it."))];
    }
    if (other)
        return [task.place ? Texts.fill(qsTr("The original %1 has only a part of its files. The complete one is %2 in %3."), name, other, task.place) : Texts.fill(qsTr("The original %1 has only a part of its files. The complete one is %2 on the desktop."), name, other)];
    return [task.place ? Texts.fill(qsTr("The original %1 has only a part of its files. The complete one is in %2."), name, task.place) : Texts.fill(qsTr("The original %1 has only a part of its files. The complete one is on the desktop."), name)];
}

function _failures(task) {
    return Array.from(task.failures ?? []);
}

function _isGone(failure) {
    return failure.original === "gone";
}

// Such an entry can be in both places.
function _isUnsure(failure) {
    return _isGone(failure) && failure.originalCanBeThere === true;
}

function _isKept(failure) {
    return !_isGone(failure) && (!!failure.original || failure.originalHasMore === true);
}

// There is no new one, or it has only a hidden name beside its original.
function _isMissed(failure) {
    return !_isGone(failure) && !_isKept(failure);
}

// Entries with the same rank keep their order, which sort() of the QML engine does not do alone.
function _byRank(failures, rank) {
    const places = failures.map((failure, place) => ({ failure, place }));
    places.sort((a, b) => rank(a.failure) - rank(b.failure) || a.place - b.place);
    return places.map(entry => entry.failure);
}

// The originals that are gone or can be gone. First those whose copy can be incomplete, and then those whose copy has
// only a hidden name.
function _gone(task) {
    const rank = failure => (failure.isIncomplete ? 0 : 2) + (failure.hiddenRest ? 0 : 1);
    return _byRank(_failures(task).filter(_isGone), rank);
}

// The originals that are still there, and first those that the user must look at. They are news also after a stop by
// the user, because the copy was complete by then, and the user has the entry two times.
function _kept(task) {
    const rank = failure => failure.originalHasMore === true ? 0 : failure.original === "part" ? 1 : failure.hiddenRest ? 2 : 3;
    return _byRank(_failures(task).filter(_isKept), rank);
}

// The only entry has no new one.
function _oneTexts(task, failure) {
    const missed = Texts.fill(task.isMove ? qsTr("%1 is not moved.") : qsTr("%1 is not copied."), failure.label ?? "");
    if (_hasFolderText(task)) {
        const texts = [_isFromFolder(task, failure) ? "" : _cause(failure.cause, failure.label), _inIt(missed)];
        return failure.hiddenRest ? texts.concat(_hiddenPart(task, failure)) : texts;
    }
    const texts = [_cause(failure.cause, failure.label), missed];
    if (failure.hiddenRest)
        texts.push(task.place ? Texts.fill(qsTr("A hidden part of it stays in %1."), task.place) : qsTr("A hidden part of it stays on the desktop."));
    return texts;
}

function _hiddenPart(task, failure) {
    const name = failure.label ?? "";
    if (_isMoved(task))
        return _inIt(Texts.fill(qsTr("A hidden part of %1 stays in it."), name));
    if (_isAway(task))
        return _inIt(Texts.fill(qsTr("A hidden part of %1 was in it."), name));
    return task.place ? Texts.fill(qsTr("A hidden part of %1 stays in %2."), name, task.place) : Texts.fill(qsTr("A hidden part of %1 stays on the desktop."), name);
}

function _countText(task) {
    // An entry whose copy is not sure is one of `done`, but the card must not say that it is there. A copy with only a
    // hidden name is not one of `done`.
    const isNotSure = failure => failure.originalHasMore === true || (_isUnsure(failure) && failure.isIncomplete === true && !failure.hiddenRest);
    const done = Math.max(0, (task.done ?? 0) - _failures(task).filter(isNotSure).length);
    if (_isMoved(task))
        return _inIt(Texts.fill(done === 1 ? qsTr("%1 of %2 items is in it.") : qsTr("%1 of %2 items are in it."), done, task.count));
    if (_isAway(task))
        return _inIt(Texts.fill(done === 1 ? qsTr("%1 of %2 items was in it.") : qsTr("%1 of %2 items were in it."), done, task.count));
    if (task.place)
        return Texts.fill(done === 1 ? qsTr("%1 of %2 items is in %3.") : qsTr("%1 of %2 items are in %3."), done, task.count, task.place);
    return Texts.fill(done === 1 ? qsTr("%1 of %2 items is on the desktop.") : qsTr("%1 of %2 items are on the desktop."), done, task.count);
}

// All of it or nothing, so there is no count. No cause is a good end. After a stop by the user, only what is still
// there is news.
function _packEnd(task) {
    if (!task.cause || (task.cause === "canceled" && !task.hiddenRest && !task.newLabel))
        return "";
    const texts = [_packCause(task)];
    if (task.newLabel) {
        // The hidden name can be an old one of this archive, so the card does not tell of a part.
        texts.push(_hasFolderText(task) ? _inIt(Texts.fill(qsTr("%1 can be in it."), task.newLabel)) : Texts.fill(qsTr("%1 can be on the desktop."), task.newLabel));
        return _joined(task, texts);
    }
    const missed = Texts.fill(qsTr("%1 is not made."), task.archive);
    texts.push(_hasFolderText(task) ? _inIt(missed) : missed);
    if (task.hiddenRest)
        texts.push(_hasFolderText(task) ? _hiddenPart(task, {
            label: task.archive
        }) : qsTr("A hidden part of it stays on the desktop."));
    return _joined(task, texts);
}

function _packCause(task) {
    if (task.cause === "specialFile")
        return qsTr("A pipe, a socket or a device cannot be packed.");
    if (task.cause === "nameNotPackable" && task.refusedLabel)
        return Texts.fill(qsTr("An archive cannot hold the name %1."), task.refusedLabel);
    return _isFromFolder(task, task) ? "" : _cause(task.cause);
}

function _linkText(cause, name) {
    return cause === "" ? "" : cause + " " + Texts.fill(qsTr("The link to %1 is not made."), name);
}

function _makeTitle(make) {
    switch (make) {
    case "folder":
        return qsTr("New folder");
    case "textFile":
        return qsTr("New text file");
    default:
        return qsTr("New file");
    }
}

// After a stop by the user, only a part that is still there is news.
function _makeText(task) {
    // The hidden name can be an old one of this file, so the card does not tell of a part.
    if (task.newLabel)
        return [_cause(task.cause), Texts.fill(qsTr("%1 can be on the desktop."), task.newLabel)].filter(text => text !== "").join(" ");
    const rest = task.hiddenRest ? qsTr("A hidden part of it stays on the desktop.") : "";
    if (task.cause === "canceled" && rest === "")
        return "";
    const missed = {
        folder: qsTr("The new folder is not made."),
        textFile: qsTr("The new text file is not made.")
    }[task.make] ?? Texts.fill(qsTr("%1 is not made."), task.label ?? "");
    return [_cause(task.cause), missed, rest].filter(text => text !== "").join(" ");
}

// The cause is the one of the first item that failed. An item that nobody could see afterwards can be in the trash. For
// several items, the count has it too, and the card names it.
function _toTrashText(task) {
    const cause = _changeCause(task.cause);
    const unsure = Array.from(task.unsure ?? []);
    if ((task.count ?? 1) === 1)
        return cause + " " + Texts.fill(unsure.length > 0 ? qsTr("%1 can be in the trash.") : qsTr("%1 is not moved to the trash."), task.label ?? "");
    const failed = task.failed ?? 1;
    const checks = unsure.slice(0, _most).map(name => Texts.fill(qsTr("Check %1."), name));
    if (unsure.length > _most)
        checks.push(_moreChecks(unsure.length - _most));
    const text = cause + " " + Texts.fill(failed === 1 ? qsTr("%1 of %2 items is not moved to the trash.") : qsTr("%1 of %2 items are not moved to the trash."), failed, task.count);
    return [text].concat(checks).join(" ");
}

function _openCause(cause) {
    switch (cause) {
    case "folderUnusable":
        return qsTr("The desktop folder is not available.");
    case "targetMissing":
        return _cause("missing");
    case "noPermission":
        return _cause(cause);
    default:
        return _cause("other");
    }
}

function _openTitle(task) {
    if (task.open === "terminal")
        return qsTr("Open a terminal here");
    if (task.open === "webPage")
        return qsTr("Open a web page");
    if ((task.count ?? 1) > 1)
        return Texts.fill(qsTr("Open %1"), Texts.items(task.count));
    return Texts.fill(task.open === "app" ? qsTr("Start %1") : qsTr("Open %1"), task.label ?? "");
}

// The title tells what did not work, so the reason is enough.
function _terminalText(task) {
    if (task.cause === "noTerminal")
        return qsTr("No terminal is set up.");
    if (task.cause === "noProgram" && (task.appName ?? "") !== "")
        return Texts.fill(qsTr("%1 is not installed."), task.appName);
    if (task.cause === "folderUnusable" && (task.label ?? "") !== "")
        return Texts.fill(qsTr("The folder %1 is not available."), task.label);
    return _openCause(task.cause);
}

// The reason of the first item that did not open, and for several items how many did not open. A cause that the other
// cards have too comes first.
function _openText(task) {
    if (task.open === "terminal")
        return _terminalText(task);
    if (task.open === "webPage")
        return task.cause === "noApp" ? qsTr("No web browser is installed.") : _cause("other") + " " + qsTr("The page is not opened.");
    const isSeveral = (task.count ?? 1) > 1;
    const name = task.label ?? "";
    const one = Texts.fill(task.open === "app" ? qsTr("%1 is not started.") : qsTr("%1 is not opened."), name);
    const failed = task.failed ?? 1;
    const count = isSeveral ? Texts.fill(failed === 1 ? qsTr("%1 of %2 items is not opened.") : qsTr("%1 of %2 items are not opened."), failed, task.count) : "";
    const app = task.open === "app" ? name : task.appName ?? "";
    let reason = "";
    // "It" and "its" need the sentence with the name before them, also for several items.
    let needsName = false;
    if (task.cause === "noProgram" && task.open === "app") {
        reason = qsTr("Its program is not installed.");
        needsName = true;
    } else if (task.cause === "noProgram" && app !== "") {
        reason = Texts.fill(qsTr("%1 is not installed."), app);
    } else if (task.cause === "noTerminal" && app !== "") {
        reason = Texts.fill(qsTr("%1 needs a terminal, and no terminal is set up."), app);
    } else if (task.cause === "missing") {
        reason = qsTr("It is not on the desktop any more.");
        needsName = true;
    } else {
        return _openCause(task.cause) + " " + (isSeveral ? count : one);
    }
    if (!isSeveral)
        return one + " " + reason;
    return (needsName ? one + " " + reason : reason) + " " + count;
}

function _wallpaperText(task) {
    const name = task.label ?? "";
    let reason = "";
    if (task.cause === "notShown")
        reason = Texts.fill(qsTr("%1 cannot be shown as a wallpaper."), name);
    else if (task.cause === "missing")
        reason = Texts.fill(qsTr("%1 does not exist any more."), name);
    else
        reason = _cause(task.cause);
    return reason + " " + qsTr("The wallpaper is not changed.");
}

// A choice about an app that was not saved. `label` is the name of the app.
function _settingText(task) {
    const text = task.setting === "defaultApp" ? qsTr("%1 is not the default app for this type.") : qsTr("%1 can still start.");
    return _cause(task.cause) + " " + Texts.fill(text, task.label ?? "");
}

// The cause for a rename, a move to the trash or an undo. Another program took the file away, and the text of "missing" is about an original.
function _changeCause(cause) {
    return _cause(cause === "missing" ? "changed" : cause);
}

// Empty when each item has its new name.
function _renameText(cause, done, count) {
    if (cause === "" || done >= count)
        return "";
    const text = done === 1 ? qsTr("%1 of %2 items has a new name.") : qsTr("%1 of %2 items have a new name.");
    return cause + " " + Texts.fill(text, done, count);
}

// Also the entry of the menu. Empty for a value that is none of these.
function undoTitle(undo) {
    switch (undo) {
    case "rename":
        return qsTr("Undo rename");
    case "move":
        return qsTr("Undo move");
    case "trash":
        return qsTr("Undo move to the trash");
    case "copy":
        return qsTr("Undo copy");
    case "newFile":
        return qsTr("Undo new file");
    case "newFolder":
        return qsTr("Undo new folder");
    case "newLink":
        return qsTr("Undo new link");
    case "newArchive":
        return qsTr("Undo new archive");
    default:
        return "";
    }
}

// What is still there after an undo of one item that failed. Empty when another program took the new one away.
function _undoText(task) {
    const name = task.label ?? "";
    if (task.cause === "missing" && ["copy", "newFile", "newFolder", "newLink", "newArchive"].includes(task.undo))
        return "";
    switch (task.undo) {
    case "rename":
        return Texts.fill(qsTr("The rename of %1 is not undone."), name);
    case "move":
        return Texts.fill(qsTr("The move of %1 is not undone."), name);
    case "trash":
        if (task.inTrash === "seen")
            return Texts.fill(qsTr("%1 is still in the trash."), name);
        return Texts.fill(qsTr("The move of %1 to the trash is not undone."), name);
    case "copy":
        if (task.inTrash === "maybe")
            return Texts.fill(qsTr("The copy of %1 can be in the trash."), name);
        return Texts.fill(qsTr("The copy of %1 is not undone."), name);
    case "newFile":
        if (task.inTrash === "maybe")
            return Texts.fill(qsTr("The new file %1 can be in the trash."), name);
        return Texts.fill(qsTr("The new file %1 is not removed."), name);
    case "newFolder":
        return Texts.fill(qsTr("The new folder %1 is not removed."), name);
    case "newLink":
        return Texts.fill(qsTr("The new link %1 is not removed."), name);
    case "newArchive":
        if (task.inTrash === "maybe")
            return Texts.fill(qsTr("The new archive %1 can be in the trash."), name);
        return Texts.fill(qsTr("The new archive %1 is not removed."), name);
    default:
        return "";
    }
}

function _undoCount(done, count) {
    return Texts.fill(done === 1 ? qsTr("%1 of %2 items is changed back.") : qsTr("%1 of %2 items are changed back."), done, count);
}

function _moreParts(count) {
    return count === 1 ? qsTr("1 more item has only a part of its files.") : qsTr("%n more items have only a part of their files.", "", count);
}

// The kinds of an item after the undo of a move. The first one is there again, with its old name or another one.
function _isBack(failure) {
    return failure.isBack === true;
}

// The new one has only a hidden name, and the other one is gone or has not changed.
function _isBackHidden(failure) {
    return !_isBack(failure) && failure.hasHiddenCopy === true;
}

// For one such item, "The one in Work does not exist any more." tells why, so no cause comes before it.
function _isOnlyHidden(failure) {
    return _isBackHidden(failure) && _isGone(failure) && !failure.originalCanBeThere;
}

// Nothing is back, and the other one is gone, lost files or has a hidden name.
function _isLost(failure) {
    return !_isBack(failure) && !_isBackHidden(failure) && (_isGone(failure) || failure.original === "part" || failure.isOriginalHidden === true);
}

function _oldFolderText(failure) {
    const place = failure.oldPlace;
    if (failure.targetFolder === "moved")
        return place ? Texts.fill(qsTr("The folder %1 was moved."), place) : qsTr("The desktop folder was moved.");
    return place ? Texts.fill(qsTr("The folder %1 is not available."), place) : qsTr("The desktop folder is not available.");
}

// The item in an old folder that is not at its place. When the folder is not available, "was in it" promises nothing.
function _backInIt(failure) {
    const name = failure.label ?? "";
    const other = failure.newLabel;
    if (failure.targetFolder !== "moved") {
        if (_isBackHidden(failure))
            return failure.isIncomplete ? qsTr("A copy with a hidden name was in it.") : qsTr("A complete copy with a hidden name was in it.");
        return other ? Texts.fill(qsTr("%1 was in it, with the name %2."), name, other) : Texts.fill(qsTr("%1 was in it."), name);
    }
    if (_isBackHidden(failure))
        return failure.isIncomplete ? qsTr("A copy with a hidden name is in it, but it can be incomplete.") : qsTr("A complete copy with a hidden name is in it.");
    if (_isDoubtful(failure))
        return other ? Texts.fill(qsTr("%1 is in it, with the name %2, but it can be incomplete."), name, other) : Texts.fill(qsTr("%1 is in it, but it can be incomplete."), name);
    return other ? Texts.fill(qsTr("%1 is in it, with the name %2."), name, other) : Texts.fill(qsTr("%1 is in it."), name);
}

// Nobody knows if the item that is back has all of the other one.
function _isDoubtful(failure) {
    return failure.isIncomplete === true || failure.originalHasMore === true;
}

function _backText(failure) {
    const name = failure.label ?? "";
    const other = failure.newLabel;
    const place = failure.oldPlace;
    if (_isDoubtful(failure)) {
        if (other)
            return place ? Texts.fill(qsTr("%1 is back in %2, with the name %3, but it can be incomplete."), name, place, other) : Texts.fill(qsTr("%1 is back on the desktop, with the name %2, but it can be incomplete."), name, other);
        return place ? Texts.fill(qsTr("%1 is back in %2, but it can be incomplete."), name, place) : Texts.fill(qsTr("%1 is back on the desktop, but it can be incomplete."), name);
    }
    if (other)
        return place ? Texts.fill(qsTr("%1 is back in %2, with the name %3."), name, place, other) : Texts.fill(qsTr("%1 is back on the desktop, with the name %2."), name, other);
    return place ? Texts.fill(qsTr("%1 is back in %2."), name, place) : Texts.fill(qsTr("%1 is back on the desktop."), name);
}

// What is left of the other one, at the place that the move had put it. Empty when it is gone, as after each good undo.
function _otherTexts(task, failure) {
    const place = task.place;
    const isHidden = failure.isOriginalHidden === true;
    const texts = [];
    if (failure.originalHasMore || failure.original === "part")
        texts.push(place ? Texts.fill(qsTr("The one in %1 has only a part of its files."), place) : qsTr("The one on the desktop has only a part of its files."));
    else if (_isKept(failure))
        texts.push(place ? Texts.fill(qsTr("The one in %1 was not deleted."), place) : qsTr("The one on the desktop was not deleted."));
    else if (failure.originalCanBeThere && !isHidden)
        texts.push(place ? Texts.fill(qsTr("The one in %1 can still be there."), place) : qsTr("The one on the desktop can still be there."));
    else if (_isGone(failure) && !isHidden && (failure.isIncomplete || !_isBack(failure)))
        texts.push(place ? Texts.fill(qsTr("The one in %1 does not exist any more."), place) : qsTr("The one on the desktop does not exist any more."));
    if (isHidden)
        texts.push(place ? Texts.fill(qsTr("A part of the one in %1 has a hidden name now."), place) : qsTr("A part of the one on the desktop has a hidden name now."));
    return texts;
}

// Nothing is back, but a part of a copy could not be removed.
function _hasHiddenPart(failure) {
    return !_isBack(failure) && !_isBackHidden(failure) && !!failure.hiddenRest;
}

function _hiddenPartTexts(failure) {
    const name = failure.label ?? "";
    const place = failure.oldPlace;
    if (_hasFolderNews(failure))
        return [_oldFolderText(failure), Texts.fill(failure.targetFolder === "moved" ? qsTr("A hidden part of %1 stays in it.") : qsTr("A hidden part of %1 was in it."), name)];
    return [place ? Texts.fill(qsTr("A hidden part of %1 stays in %2."), name, place) : Texts.fill(qsTr("A hidden part of %1 stays on the desktop."), name)];
}

function _hasNews(task, failure) {
    if (!_isBack(failure))
        return _isBackHidden(failure) || _isLost(failure) || _hasHiddenPart(failure);
    return !!failure.newLabel || _hasFolderNews(failure) || failure.hasWriteError === true || _otherTexts(task, failure).length > 0;
}

// First the items that the user must look at.
function _backRank(failure) {
    if (_isLost(failure))
        return 0;
    if (_isGone(failure) && failure.isIncomplete)
        return 1;
    if (_isBackHidden(failure))
        return 2;
    if (failure.originalHasMore || _hasHiddenPart(failure))
        return 3;
    return failure.original === "part" ? 4 : _isKept(failure) ? 5 : _hasFolderNews(failure) ? 6 : failure.newLabel ? 7 : 8;
}

// The sentences about one item. With `isSameFolder`, the sentence before them is about an item in the same old folder,
// so "it" is clear.
function _backTexts(task, failure, isSameFolder) {
    const others = _otherTexts(task, failure);
    const missed = Texts.fill(qsTr("The move of %1 is not undone."), failure.label ?? "");
    if (_isLost(failure) || _hasHiddenPart(failure))
        return [missed].concat(others, _hasHiddenPart(failure) ? _hiddenPartTexts(failure) : []);
    if (_isBackHidden(failure)) {
        // The other sentences do not name the item.
        const texts = (_isSeveral(task) || !_isOnlyHidden(failure) ? [missed] : []).concat(others);
        const place = failure.oldPlace;
        if (_hasFolderNews(failure))
            return texts.concat(_oldFolderText(failure), _backInIt(failure));
        if (failure.isIncomplete)
            return texts.concat(place ? Texts.fill(qsTr("A copy with a hidden name is in %1, but it can be incomplete."), place) : qsTr("A copy with a hidden name is on the desktop, but it can be incomplete."));
        return texts.concat(place ? Texts.fill(qsTr("A complete copy with a hidden name is in %1."), place) : qsTr("A complete copy with a hidden name is on the desktop."));
    }
    if (_hasFolderNews(failure))
        return [isSameFolder ? "" : _oldFolderText(failure), _backInIt(failure)].concat(others);
    // Only its disk reported an error, and that has a sentence of its own.
    return failure.newLabel || others.length > 0 ? [_backText(failure)].concat(others) : [];
}

function _isSameFolder(one, other) {
    return one.targetFolder === other.targetFolder && (one.oldPlace ?? "") === (other.oldPlace ?? "") && one.oldFolder === other.oldFolder;
}

function _backEnds(task) {
    const back = _byRank(_failures(task).filter(failure => _hasNews(task, failure)), _backRank);
    const first = back.slice(0, _most);
    const texts = [];
    let last = null;
    for (const failure of first) {
        texts.push(..._backTexts(task, failure, last !== null && _isSameFolder(last, failure)));
        last = _isBack(failure) && _hasFolderNews(failure) && _otherTexts(task, failure).length === 0 ? failure : null;
    }
    // An item that the user cannot look at is not named here.
    const faults = first.filter(failure => failure.hasWriteError && _isBack(failure) && (!_hasFolderNews(failure) || failure.targetFolder === "moved"));
    if (faults.length > 0)
        texts.push(qsTr("The disk reported an error."), ...faults.map(failure => Texts.fill(qsTr("Check %1."), _newName(failure))));
    if (back.length > _most)
        texts.push(_moreChecks(back.length - _most));
    return texts;
}

function _moreChecks(count) {
    return count === 1 ? qsTr("Check 1 more item.") : qsTr("Check %n more items.", "", count);
}

// Empty after a stop by the user, and when each item is changed back. But a loss of files is always news.
function _undoEnd(task) {
    if (undoTitle(task.undo) === "")
        return "";
    const cause = _changeCause(task.cause);
    const count = Math.max(task.count ?? 1, 1);
    const done = task.done ?? 0;
    const partial = Array.from(task.partial ?? []);
    const back = task.undo === "move" ? _backEnds(task) : [];
    const moved = task.undo === "move" ? _failures(task) : [];
    const isBack = done >= count || (count === 1 && (partial.length > 0 || moved.some(failure => _isBack(failure) || _isOnlyHidden(failure))));
    const texts = [];
    if (task.cause !== "canceled" && !isBack)
        texts.push(cause, count > 1 ? _undoCount(done, count) : moved.some(failure => _hasNews(task, failure)) ? "" : _undoText(task));
    if (partial.length > 0)
        texts.push(qsTr("The trash was emptied in part."));
    texts.push(...partial.slice(0, _most).map(name => Texts.fill(qsTr("%1 has only a part of its files."), name)));
    if (partial.length > _most)
        texts.push(_moreParts(partial.length - _most));
    texts.push(...back);
    if (["copy", "move"].includes(task.undo))
        texts.push(..._oldEnds(task));
    return texts.filter(text => text !== "").join(" ");
}

// The card names so many entries of each kind, and counts the others.
const _most = 3;

// The items that are still in the trash. With `isUnsure`, nobody knows if the user deleted the item, so only the user
// can delete it for good. The card says "is" only when each of them was seen there. After a stop by the user, `failures`
// does not have the items that had no turn, so no count would be true.
function _trashEnd(task) {
    const left = _failures(task);
    if (left.length === 0 || left.some(failure => failure.cause === "canceled"))
        return "";
    const unsure = left.filter(failure => failure.isUnsure === true);
    const other = left.find(failure => failure.isUnsure !== true);
    // An undo that ran at that moment kept its item in the trash. That is no cause for the others.
    const known = left.find(failure => failure.isUnsure !== true && failure.cause !== "usedByUndo");
    const texts = known ? [_changeCause(known.cause)] : [];
    const isSeen = left.every(failure => failure.isInTrash === true);
    if (left.length === 1)
        texts.push(Texts.fill(isSeen ? qsTr("%1 is still in the trash.") : qsTr("%1 can still be in the trash."), left[0].label ?? ""));
    else if (isSeen && unsure.length === 0 && left.length === task.count)
        texts.push(qsTr("The trash is not emptied."));
    // Nobody could look into the trash, so a number would say too much.
    else if (unsure.length === 0 && !left.some(failure => failure.isInTrash === true))
        texts.push(qsTr("Some items can still be in the trash."));
    else
        texts.push(Texts.fill(isSeen ? qsTr("%1 of %2 items are still in the trash.") : qsTr("%1 of %2 items can still be in the trash."), left.length, Math.max(task.count ?? 0, left.length)));
    if (unsure.length === 0)
        return texts.join(" ");
    if (left.length === 1)
        texts.push(qsTr("It is not certain that you deleted it. Open the trash to check it."));
    else if (!other)
        texts.push(qsTr("It is not certain that you deleted them. Open the trash to check them."));
    else if (unsure.length === 1)
        texts.push(Texts.fill(qsTr("It is not certain that you deleted %1. Open the trash to check it."), unsure[0].label ?? ""));
    else
        texts.push(qsTr("It is not certain that you deleted some of them."), ...unsure.slice(0, _most).map(failure => Texts.fill(qsTr("Check %1."), failure.label ?? "")));
    if (other && unsure.length > _most)
        texts.push(_moreChecks(unsure.length - _most));
    return texts.join(" ");
}

function _goneEnds(task, failures) {
    const texts = [].concat(...failures.slice(0, _most).map(failure => _goneTexts(task, failure)));
    return failures.length > _most ? texts.concat(_moreGone(task, failures.slice(_most))) : texts;
}

function _keptEnds(task, failures) {
    const first = failures.slice(0, _most);
    const more = failures.length > _most ? [_moreKept(failures.length - _most)] : [];
    const texts = list => [].concat(...list.map(failure => _keptTexts(task, failure)));
    if (!_hasFolderText(task))
        return texts(first).concat(more);
    // What is in the folder follows the sentence about the folder, and the warnings come last. Only the number of the
    // others never comes first, because "more" needs an original before it.
    const sure = texts(first.filter(failure => !failure.originalHasMore));
    const warnings = texts(first.filter(failure => failure.originalHasMore));
    return sure.length > 0 ? sure.concat(more, warnings) : warnings.concat(more);
}

function _moreGone(task, failures) {
    const unsure = failures.filter(_isUnsure).length;
    const count = failures.length - unsure;
    const texts = [];
    if (count > 0)
        texts.push(count === 1 ? qsTr("1 more original does not exist any more.") : qsTr("%n more originals do not exist any more.", "", count));
    if (unsure > 0)
        texts.push(unsure === 1 ? qsTr("1 more original can still be there.") : qsTr("%n more originals can still be there.", "", unsure));
    const hidden = failures.filter(failure => failure.hiddenRest && !failure.isIncomplete).length;
    if (hidden > 0)
        texts.push(_moreHidden(task, hidden));
    const incomplete = failures.filter(failure => failure.isIncomplete).length;
    // When the folder is not available, no sentence before this one tells it.
    if (incomplete > 0 && !_isAway(task))
        texts.push(incomplete === 1 ? qsTr("1 more copy can be incomplete.") : qsTr("%n more copies can be incomplete.", "", incomplete));
    return texts;
}

// The new ones that the disk did not write without an error. A new one that the user cannot look at is not there.
function _writeEnds(task) {
    if (_isAway(task))
        return [];
    const failures = _failures(task).filter(failure => failure.hasWriteError && (_isKept(failure) || (_isGone(failure) && !failure.hiddenRest)));
    if (failures.length === 0)
        return [];
    const count = failures.length - _most;
    const texts = failures.slice(0, _most).map(failure => Texts.fill(qsTr("Check %1."), _newName(failure)));
    if (count > 0)
        texts.push(_moreChecks(count));
    return [qsTr("The disk reported an error.")].concat(texts);
}

function _oldText(failure) {
    const name = failure.label ?? "";
    switch (failure.oldInTrash) {
    case "seen":
        return Texts.fill(qsTr("The old %1 is in the trash."), name);
    case "maybe":
        return Texts.fill(qsTr("The old %1 can be in the trash."), name);
    case "gone":
        return Texts.fill(qsTr("The old %1 is not in the trash any more."), name);
    default:
        return "";
    }
}

// After a "Replace" or its undo that failed, the old ones that did not come back. The card says "is" only for one that
// was seen there. After a stop by the user this is news too.
function _oldEnds(task) {
    const failures = _failures(task).filter(failure => _oldText(failure) !== "");
    const texts = failures.slice(0, _most).map(_oldText);
    return failures.length > _most ? texts.concat(_moreChecks(failures.length - _most)) : texts;
}

// The user sees none of these copies in the folder, so they have a number of their own.
function _moreHidden(task, count) {
    if (_isMoved(task))
        return _inIt(count === 1 ? qsTr("1 more complete copy with a hidden name is in it.") : qsTr("%n more complete copies with a hidden name are in it.", "", count));
    if (_isAway(task))
        return _inIt(count === 1 ? qsTr("1 more complete copy with a hidden name was in it.") : qsTr("%n more complete copies with a hidden name were in it.", "", count));
    if (task.place)
        return Texts.fill(count === 1 ? qsTr("1 more complete copy with a hidden name is in %1.") : qsTr("%n more complete copies with a hidden name are in %1.", "", count), task.place);
    return count === 1 ? qsTr("1 more complete copy with a hidden name is on the desktop.") : qsTr("%n more complete copies with a hidden name are on the desktop.", "", count);
}

function _moreKept(count) {
    return count === 1 ? qsTr("1 more original is still there.") : qsTr("%n more originals are still there.", "", count);
}

// What the user must know after the end. Empty when all is well, also after a stop that left nothing behind.
function transferEnd(task) {
    if (task.link)
        return _linkText(_cause(task.cause), task.label ?? "");
    if (task.make)
        return _makeText(task);
    if (task.isWallpaper)
        return _wallpaperText(task);
    if (task.setting)
        return _settingText(task);
    if (task.open)
        return _openText(task);
    if (task.isTrash)
        return _toTrashText(task);
    if (task.isRename && (task.count ?? 1) === 1)
        return (task.done ?? 0) > 0 ? "" : _changeCause(task.cause);
    if (task.isRename)
        return _renameText(_changeCause(task.cause), task.done ?? 0, task.count);
    if (task.isEmptyTrash)
        return _trashEnd(task);
    if (task.undo)
        return _undoEnd(task);
    if (task.archive)
        return _packEnd(task);
    const gone = _gone(task);
    const kept = _kept(task);
    const missed = _failures(task).filter(_isMissed);
    const old = _oldEnds(task);
    if ((task.count ?? 1) === 1) {
        if (gone.length > 0)
            return _joined(task, _goneTexts(task, gone[0]).concat(_writeEnds(task), old));
        if (kept.length > 0)
            return _joined(task, _keptTexts(task, kept[0]).concat(_writeEnds(task), old));
        const failure = missed.find(entry => entry.cause !== "canceled" || entry.hiddenRest || old.length > 0);
        return failure ? _joined(task, _oneTexts(task, failure).concat(old)) : "";
    }
    const texts = [];
    // A copy with only a hidden name is not one of `done`. Its cause comes last, because "Try again" is for the others.
    const failed = missed.concat(gone.filter(failure => failure.hiddenRest)).filter(failure => failure.cause !== "canceled");
    if (failed.length > 0) {
        const cause = failed.find(failure => !_isFromFolder(task, failure));
        texts.push(cause ? _cause(cause.cause, cause.label) : "", _countText(task));
    }
    texts.push(..._goneEnds(task, gone));
    texts.push(...missed.filter(entry => entry.hiddenRest).map(failure => _hiddenPart(task, failure)));
    texts.push(..._keptEnds(task, kept));
    texts.push(..._writeEnds(task), ...old);
    return texts.length > 0 ? _joined(task, texts) : "";
}

// The names for a second try: only what failed, and never an entry whose original is gone or that
// has its new name. A folder that was moved or deleted is not at its place again after a click. The step of an undo is
// gone, and the list of the trash too. A new archive needs all of its items again, and never when it can be there.
function retryNames(task) {
    const isAway = ["moved", "deleted"].includes(_targetFolder(task));
    if (task.archive)
        return isAway || task.newLabel || _notAgain.includes(task.cause) ? [] : Array.from(task.fileNames ?? []);
    if (task.undo || task.open || task.make || task.isTrash || task.isEmptyTrash || isAway)
        return [];
    return _failures(task).filter(failure => _isMissed(failure) && !_notAgain.includes(failure.cause)).map(failure => failure.fileName);
}
