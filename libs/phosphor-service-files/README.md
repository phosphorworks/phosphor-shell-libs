<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# phosphor-service-files

This library gives a desktop shell the files of the user's desktop folder (`XDG_DESKTOP_DIR`) as a list model. It
does the file actions of the user in it, starts the app links that the user allowed, and opens the files with the
installed apps.

## Responsibility

The library reads the folder, follows the changes of other programs, and sorts the entries. It changes a file or
starts a program only when the shell calls it. It has no UI and no text for the user.

- Find the desktop folder in `user-dirs.dirs`, and follow a change of that file.
- Show no entry when the desktop folder is the home folder, is missing or cannot be read, and tell why.
- Give plain data for each entry, with the name, icon and URL of a `.desktop` file.
- Give file names in a form that is safe to show, and check a new name.
- Make a folder, an empty text file, a file from a template or a link, rename one entry or several, move entries to
  the trash, and undo these actions.
- Copy and move files and folders to the desktop folder, from it, or in it. Ask about a name that is taken, replace the
  old file on request, tell the progress, stop, and undo.
- Pack entries into a new zip archive.
- Cut, copy and paste files, also between this library and other file managers.
- Count the entries of the trash, and empty it.
- Keep the approvals of the user for app links. Start an app link only with an approval, or when it is a link to an app
  of the system.
- Make a link to an app or to a location.
- Tell which installed apps have a link on the desktop, and move these links to the trash.
- Open the entries with the installed apps, list these apps, and change the default app of a type.
- Tell the type, the rights and the size of entries for a dialog with their properties.

Thumbnails and the places of the icons are not part of this library. The list of all installed apps comes from
`phosphor-shell-launcher`.

## Key types

| Type | Role |
| --- | --- |
| `DesktopFolderModel` | A `QAbstractListModel` of the folder, with the sort key, `foldersFirst`, `showHidden`, `approvalStore`, `state` and `reason`. `appIds` has the installed apps with a link in it. |
| `FileActions` | The actions on the files of one folder, with `finished()` for each call, `canUndo` and `undoAction`. |
| `AppLinks` | The approval and the start of the app links (`.desktop` files) of one folder, and new links, with `finished()` for each call. |
| `AppLinkResult` | The end of one call, as a plain struct: the `id`, the exact `fileName`, `isAllowed`, the `error` and an English `reason`. |
| `AppLinkInfo`, `AppLinkAction` | What the user must know before an approval, and the menu of the app. |
| `FileOpener` | Opens entries of one folder with their default app or a chosen one, opens an address or the folder itself, shows an entry in the file manager, lists the apps, and sets the default app of a type, with `finished()` for each call. |
| `FileOpenResult`, `FileOpenApp`, `FileOpenFailure` | The end of one call, one app of the lists, and one entry that was not opened. `appName` of a failure is the app that did not start. |
| `FileProperties`, `FilePropertiesResult` | The type, the rights and the size of entries, for a dialog. |
| `FileActionResult` | The end of one action, as a plain struct: the `id` of the call, the exact `fileName`, the `error` and an English `reason`. An action on several entries gives `fileNames` and `failures`, and a rename gives `oldNames` too. A rename and a new entry also give `fileIds`. An undo gives `undoNames`, also when it failed. That of a copy or a move gives `undoFolder` too. |
| `FileConflict`, `FileFacts` | The question of a copy or a move about a name that is taken, with the data of both files. `canReplace` tells if "Replace" is possible. |
| `FileTransferProgress` | How far a copy, a move, a `pack()` or a `makeFromTemplate()` is: bytes, entries, the name of the present one, and the name that the first new one got (`firstNewName`). |
| `FileActionFailure` | One entry that such an action left alone: the exact `fileName`, the `error` and the `reason`. |
| `FileClipboard`, `FilePaste` | Cut, copy and paste for one `FileActions`, with `canPaste` and `cutNames`. The app reads and writes the clipboard. |
| `ClipboardFiles`, `readClipboardFiles()`, `writeClipboardFiles()` | The files on a clipboard, and their formats. |
| `FileShare` | Lets browsers in a sandbox, and programs built on them, read the files of a drag. |
| `SameDiskFolders` | The `names` of the folder icons on the disk of the desktop, for `sameDiskFolders` of the view. |
| `TemplateList` | The templates of the user for new files: `labels`, `paths` and `fileIds`. |
| `TrashState` | The `count` of the entries in the trash, and `isEmpty`, for the icon of the trash. |
| `FileEntry` | The data of one row, as a plain struct. `fileName` has the exact bytes of the name on the disk, and it is the key of the entry. |
| `NodeId` | Which file a row shows: device, inode and time of birth. `toText()` gives the text of the role `fileId`, and `nodeIdFromText()` reads it. |
| `EntryKind`, `FolderState`, `SortKey`, `FileAction`, `FileActionError`, `FileOutcome`, `TargetFolder`, `FileConflictAnswer`, `FileNameError`, `FilePasteError` | The enums. QML reads them from `Files`, such as `Files.Picture`. |
| `displayText()` | Text of another program with U+FFFD for each control character, line break and direction character, for most characters that show nothing, and for each mark that makes a stack on a letter too high. A letter can have four marks, and six more marks that have a width. Two more letters can join below it, and more in the scripts of India. Duployan shorthand and the Indic Siyaq numbers become U+FFFD, because the text after them goes back over them. The break U+200B, the joiners (U+200C, U+200D), the variation selectors and the tag characters stay. |
| `hasVisibleText()` | False for a text that shows nothing, such as only spaces and joiners. |
| `checkFileName()` | Checks a name for a new file, and gives a `FileNameError` when it is not valid. |
| `isArchiveType()` | True for the MIME type of an archive. It is the rule for the kind `Archive`. |

## Use

In the C++ composition root of the shell:

```cpp
#include <PhosphorServiceFiles/QmlRegistration.h>

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    PhosphorServiceFiles::registerQmlTypes();
    // ... load shell.qml
}
```

A view of the desktop folder:

```qml
import Phosphor.Service.Files 1.0

DesktopFolderModel {
    id: files
    approvalStore: shell.stateFolder + "/allowed-apps.json" // an absolute path
    sortKey: Files.Modified
    sortReversed: true
}

GridView {
    model: files
    visible: files.state === Files.Ready
    delegate: Text {
        required property string label
        text: label
        textFormat: Text.PlainText
    }
}
```

The actions, with base names from the translation of the shell:

```qml
FileActions {
    id: actions
    folder: files.folder
    onFinished: result => {
        if (result.error === Files.Exists)
            dialog.showNameIsTaken();
        else if (result.error === Files.NoError && result.action === Files.NewFolder && !result.isUndo)
            view.startRename(result.fileName);
    }
}

// actions.makeFolder(qsTr("New folder"))
// actions.rename(fileName, fileId, field.text), with the roles `fileName` and `fileId` of the row
// actions.renameAll([fileName, otherFileName], [fileId, otherFileId], field.text): "Trip 1.png", "Trip 2.txt"
// actions.moveToTrash([fileName, otherFileName], [fileId, otherFileId])
// actions.listTrash(), then ask with `count`, then actions.emptyTrash(id of the list)
```

A copy and a move, with their questions and their progress:

```qml
FileActions {
    id: actions
    folder: files.folder
    onConflict: conflict => dialog.ask(conflict) // with "Replace" only when conflict.canReplace is true
    onTransferProgress: progress => tasks.show(progress)
}

// actions.copyHere(["/home/maya/Documents/Notes.txt"]), for a paste or a drop
// actions.copyTo([fileName], "/home/maya/Documents")
// actions.duplicate([fileName])
// actions.pack([fileName, otherFileName], [fileId, otherFileId], "Archive.zip")
// actions.makeFromTemplate(templates.paths[index], templates.fileIds[index]), with a `TemplateList`
// actions.moveHere(paths) and actions.moveTo([fileName], [fileId], "/home/maya/Documents")
// actions.copyInto([fileName], folderName, folderId), for a drop onto a folder icon
// The click on "Keep both": actions.answer(conflict.question, Files.KeepBoth, forAll)
// The click on "Replace": actions.answer(conflict.question, Files.Replace, forAll)
// The close button of the task: actions.cancel(id)
```

The app links, with a question before the first start:

```qml
AppLinks {
    id: links
    folder: files.folder
    approvalStore: files.approvalStore // without a store, allow() fails
    onFinished: result => {
        if (result.operation === AppLinks.Launch && result.error === AppLinks.NotAllowed)
            links.inspect(result.fileName);
        else if (result.operation === AppLinks.Inspect && result.error === AppLinks.NoError)
            dialog.ask(result.fileName, result.info);
        else if (result.operation === AppLinks.Allow && result.error === AppLinks.NoError)
            links.launch(result.fileName);
    }
}

// The click on "Allow and start": links.allow(fileName, info.token)
```

"Add to desktop" and "Remove from desktop" in a list of the installed apps. Here, `app` has the `id`, the path of the
`.desktop` file and the `name`:

```qml
// files.state === Files.Ready: only then show one of the two entries
// files.appIds.includes(app.id): "Remove from desktop", else "Add to desktop"
// const baseName = app.name.replace(/\//g, "-").replace(/^\.+/, "") || app.id
// links.makeAppLink(app.filePath, baseName)
// actions.moveAppLinksToTrash(files.fileNamesOfApp(app.id), app.id)
```

A name with "/" or with only dots gives `InvalidName`, so the base name has none of them. The library leaves out the dots
at the start, because a hidden file is in no row. The label on the desktop still is the name of the app.

"Open" and "Open with":

```qml
FileOpener {
    id: opener
    folder: files.folder
    approvalStore: files.approvalStore
    terminalCommand: links.terminalCommand
    removedVariables: links.removedVariables
    onFinished: result => {
        for (const failure of result.failures) {
            if (failure.error === FileOpener.NotAllowed)
                links.inspect(failure.fileName); // the question of the app links
        }
        if (result.operation === FileOpener.ListApps && result.error === FileOpener.NoError)
            menu.show(result.apps, result.otherApps, result.mimeType, result.typeText);
    }
}

// opener.open([fileName, otherFileName])
// opener.listApps([fileName]), then opener.open([fileName], app.id)
// The switch "Always use this app": opener.setDefaultApp(mimeType, app.id)
```

In QML, `fileName` is an `ArrayBuffer` with the exact bytes. `DesktopFolderModel.rowOf()` takes it. The row of a new
entry comes a moment after `finished()`. QML passes `undefined` as the text "undefined", so `makeFolder(undefined)`
makes a folder with that name. Check the text before the call.

## States

Only `Ready` has rows. `reason` gives an English text for a log or for IPC.

| State | When |
| --- | --- |
| `Loading` | The first scan of the folder has not ended. |
| `Ready` | The rows show the folder. |
| `HomeFolder` | The desktop folder is the home folder, also through a link. `XDG_DESKTOP_DIR="$HOME/"` gives this state. |
| `Missing` | There is no folder at the path. The model fills when the folder appears. `makeFolder()` makes it in the thread of the model. |
| `NotAFolder` | There is a file at the path. |
| `Unreadable` | The user has no right to read the folder, or the disk gives an error. |

## Entries

- A link has the kind, the size and the time of its target. `isDangling` is true when the target cannot be reached.
- `mayLaunch` is true for a `.desktop` file with `Type=Application` that may start (see "App links"). Only then is its
  `Name` the label. A location link always shows its `Name`.
- A `.desktop` file that is larger than 1 MiB is a plain file. So is one that has no valid group `Desktop Entry`.
- The kind `Archive` is for a file with a type of an archive, such as `.zip`, `.7z`, `.rar`, `.tar` or a compressed
  `.tar`. `isArchiveType()` has an exact list of types, and the parents of a type do not count. So a document or a
  package for an app, such as `.odt`, `.jar`, `.deb` or `.rpm`, is a `File`, and so are a disk image and a single
  compressed file (`.txt.gz`). A package that has no type of its own in the MIME database, such as `.pkg.tar.zst` or
  `.gem`, is an `Archive`. The rare formats that are not in the list, such as `.sitx`, `.dar` and `.bcpio`, are a
  `File`. With `SortKey::Type`, the archives are among the other files.
- `isSystemApp` is true for a link to an app that only root can change. It starts with no approval, and `disallow()`
  cannot stop that. So show no switch for it.
- All text of an entry comes from other programs. Only `label` is safe to show. Check `url` before you open it.
- `mayLaunch` is the right at the time of the scan, and it follows the store of the approvals. `AppLinks::launch()`
  checks again, because the file can change between the scan and the start.
- A name that is not valid UTF-8 has its row too. `nameIsUtf8` is false, `label` has U+FFFD for each bad byte, and
  `path` is empty. An action on such a file needs `fileName`.
- `changed` is the time of the last change of the file, of its rights or of one of its names (`ctime`). A program cannot
  set it. When a file was moved away and back, all other roles are the same, but this one is new. So a view that reads
  the file knows that it must read it again. It stays the same when a folder above the file was away, for example the
  folder of a target. For a link, it is the later time of the link and the target. FAT keeps no such time.
- `fileId` tells which file the row shows. It is text, because a number of QML cannot hold an inode of 64 bits. Give it
  to an action as it is. It is empty when the system tells nothing about the entry.

## Actions

- **The file that the user saw.** `rename()`, `renameAll()`, `moveToTrash()`, `moveTo()` and `moveInto()` take the
  `fileId` of each row, and `makeFromTemplate()` takes that of the template. When the name has another file now, that
  entry gives `ChangedSince` and nothing of it changes. The next try can use the new id. The user can still want that,
  so do not try again without the user.
- **The view after a refusal.** Each `DesktopFolderModel` and each `TemplateList` of the process reads its folder again
  after `ChangedSince`, `SourceMissing` and `SourceKept`. The scan begins after `finished()`, so a slot of that signal
  still sees the old `fileId`.
- **An editor that saves.** Many editors save with a new file in the place of the old one. The model reads the folder
  again after that, and the row has the new `fileId`. So an action refuses only when the view does not show the new file
  yet, or when the save came while the entry waited for its turn, for an answer or for its copy to another disk.
- **An id that cannot be read.** It is refused as another file. So is an empty one, a name with two ids, and each entry
  when the two lists do not have the same length.
- **Replaced during the action.** The action looks at the file again after its rename. Another file goes back to its
  name, and it never replaces an entry. When its name is taken by then, it stays where it is. For `rename()`, `fileName`
  tells the place. For the trash and a move, `reason` tells it.
- **Actions with no id.** `moveHere()` has only paths, because a drop of another program has no more. It moves what is
  at the path when its turn comes. `movePathsInto()` finds the ids itself. `moveAppLinksToTrash()` looks at the content
  of each file. `makeLink()` and the copies take no original away.
- **Names.** A new entry with a name that is taken gets the next free number, before the extension: "New text file
  2.txt". A base name that is too long gets shorter, and no character is divided. `rename()` never uses a number.
- **Several entries.** `renameAll()` gives entries one name and a number, in the order of the list. It takes the text
  that the user typed. When the text ends with the extension of the first entry, that part goes away. Upper and lower
  case count. Each entry keeps its own extension: "Trip 1.png", "Trip 2.png", and "Trip 3" for a folder.
- **The numbers of `renameAll()`.** The number only goes up, also over different extensions. Each entry gets the next
  one whose name is free. An entry that has exactly this name keeps it. The name that another entry of the list has at
  the start is never free, also in another case. So `renameAll()` gives no entry the old name of another one. The
  numbers can have gaps: "Trip 2" and "Trip 1" become "Trip 2" and "Trip 3". A second call can fill such a gap.
- **Names before the rename.** A view must not make these names itself. The library tells them only in the result.
- **Faults of `renameAll()`.** It looks at each entry before the first rename. When an entry is missing or its name has
  another file, nothing changes. After that, an entry that fails keeps its name, and the others go on.
- **The result of `renameAll()`.** It is what the disk shows after the last step. `oldNames` and `fileNames` have the
  name of each entry before and now, for the places of the icons. An entry that kept its name is there too. An entry of
  `failures` is there only when its new name can have a file because of the call. That can be a file that another
  program put at the old name just before the rename. `reason` tells the name, and `undo()` gives that file the old
  name.
- **Other files at a new name.** When the look after a rename finds the file of another program, that file goes back to
  the old name. A file of the same call stays, because the way back could give it the name of another entry.
- **The undo of `renameAll()`.** One `undo()` gives each changed entry its old name back. It leaves an entry alone when
  its old name is taken, or when the new name has another file. When each entry kept its name, there is no undo step,
  and the step before stays the next one.
- **Which file has a name now.** `fileIds` tells the `fileId` of each new name after `rename()`, `renameAll()` and their
  undo, and of a new folder, text file or link. So a view can tell a renamed file from a file that another program made.
- **App links in `renameAll()`.** Only the name of the file changes. The desktop still shows the name of the app. When
  the command of the link uses `%k` or `%c`, the link needs a new approval.
- **No replacement.** The call that makes a name also tells that the name is taken. A file that another program makes at
  the same moment stays.
- **Disks with no safe rename.** Some disks do not know `RENAME_NOREPLACE`, such as NFS and some FUSE disks. There,
  `rename()`, `renameAll()`, a change of case and the undo of a folder, a link or a rename give `NotSupported`.
  `moveToTrash()` and the undo of a text file give `NoTrash`. They change nothing. New folders, text files and links
  work.
- **Characters.** Some disks refuse a character, such as ":" on FAT. A new folder or text file then gives `InvalidName`
  with `RefusedByDisk`. For `rename()`, the disk gives the same answer as one with no safe rename, so the error is
  `NotSupported`.
- **Case.** A change of only the case of a name works on a disk that ignores case. The entry has a temporary name for a
  moment.
- **Links.** A new link has the absolute path of the entry. An action on a link changes the link and not its target.
- **Undo.** `undo()` takes back the last 50 actions, in memory only. It works in the folder of the action. There is no
  redo. An undo that fails takes its step away, so the next `undo()` takes the action before it.
- **What undo refuses.** Undo acts only on the entry that the action made, renamed or moved: the same device, inode and
  time of birth. A new folder must be empty. A new text file must be empty with no write since then. A file from a
  template must have the size and the time that it had then. A new right or an extended attribute does not count as a
  change.
- **Undo of a text file.** The file goes to the trash and is not deleted. Another program can have it open, or can be
  about to open it. The text that it writes is then in the trash. Without a trash, the undo gives `NoTrash` and the
  file stays.
- **A disk that fails.** `moveToTrash()` and the undo of a new text file and of a copy move an entry to the trash. When
  the disk fails, the library can be unable to tell if the entry went there. The action then fails, and `canBeInTrash`
  is true, in the result for the undo of a text file and else in the failure of the entry. The entry is at its name, in
  the trash, or at both, and its info file stays. The value is false when the looks showed where it is. When that is the
  trash, `reason` tells it. `emptyTrash()` does not delete such an entry.
- **An undo that leaves an entry in the trash.** When the undo of a move to the trash fails, the library looks at the
  entry again. `isInTrash` is true when it is there. It is false in each other case: the look failed, an
  `emptyTrash()` of this process deletes the entry at that moment, or the entry is not at its place in the trash.
  `NotInTrash` tells the last two cases. But after an error of the disk at the way back, the error is that of the disk,
  and `reason` tells that the entry is not at its name in the trash. The trash itself can be away too, such as that of
  a disk that is not mounted.
- **A fault that was none.** A disk can do a rename and report an error. The library looks at both names after
  each rename that failed, and the action goes on when the entry has its new name. Some disks give each name its own
  inode number. There, only `rename()`, `renameAll()` and their undo can know that. Another action fails, and its entry
  can have its new place or a hidden name. A disk can also stop between the two names, or refuse the look. The action
  fails then, and what has a hidden name gets its old name again. When a hidden name stays, the result tells it.
- **Queue.** The actions run one after the other in a thread of their own. Only `emptyTrash()`, each copy, each move,
  each `pack()` and each `makeFromTemplate()` have another thread. The destructor and `std::exit()` wait 500 ms at
  most for all threads together. The actions behind the one that runs do not start. A `moveAppLinksToTrash()` that
  still reads the installed apps then moves nothing.

An action works with the name of an entry, and other programs can change the folder at the same time. These cases stay
open:

- On a disk with no time of birth, a new file that got the inode of the removed one has the same `fileId`. When only
  one of two ids has a time of birth, they are not the same, and the action refuses.
- All hard links of a file have one `fileId`. When another program puts one link at the name of another one, the action
  does not see it. The content is the same.
- Some disks, such as FAT, can give a file another inode number when the kernel had to forget the file. The action then
  refuses once, and the next try works.
- Some FUSE disks give each name its own inode number. `rename()` and its undo work there. `moveToTrash()` and a move on
  such a disk give `ChangedSince` each time, and the file stays. When the number comes only from the name and there is
  no time of birth, a new file with the same name has the same `fileId`. On a disk with no time of birth that also finds
  an open file by its path, `rename()` takes another file with the same type, size and time for the one of the user.
  Files that were made in the same step of the clock have one time of birth, and count as files without one.
- When the disk fails just after a rename or a move on one disk, the last look can fail too. The file is then at its new
  place, and nothing tells if another program replaced it just before. Nothing is replaced or removed. The undo of a
  copy and of a new text file tells it with `canBeInTrash`.
- After a rename or a move on one disk, another program can replace the file at its new name before the last look, or
  between that look and the way back. Its file then goes to the old name. No file is lost. `renameAll()` leaves a file
  of the same call where it is. A file with another number for each name is not known as one of the call.
- `renameAll()` uses no hidden name. So it cannot change only the case of a name on a disk that ignores case: "trip 1"
  gets the next free number there. `rename()` of one entry can do it.
- `renameAll()` finds another file at a name by its id. Two hard links have one id. Some disks have no time of birth
  and make the id from the name. There, nothing tells that another program exchanged or replaced such files at the
  moment of the rename. The result can then name the wrong file, but nothing is replaced or lost.
- When other programs exchange files during `renameAll()`, two entries can have the names of each other after it, or
  after its undo. The result tells each name that the library gave.
- An end of the process during `renameAll()` leaves some entries with the new name, and nothing undoes them later.
  `cancel()` does not stop this action.
- When a disk reports an error for a rename of `renameAll()` and then does not tell what has the names, the result can
  have the wrong one of the two.
- When a disk says wrongly that the new name is taken or the old one is missing, and another program saved the file just
  before, `reason` tells the new name. The result and the undo do not have it, because the file there can also be one
  that the other program put there itself.
- When a disk reports an error for a rename of `renameAll()` or its undo, and then refuses the look at both names,
  `reason` tells the new name. The result and the undo do not have it.
- When the disk reports another error, and both names have files of other programs then, `renameAll()` cannot tell if it
  moved one of them. The result has the one at the new name, and the undo can give it the old name when that is free.
- On a disk that makes the id only from the name, each file at the old name looks like one of the call. So the undo of
  `renameAll()` leaves the file of another program there, and tells it. The undo of `rename()` puts it back.
- When a server does a rename only after it reported an error, the result does not tell the new name, and the undo does
  not have it. With `renameAll()`, that can be at any time until the end of the call.
- When a disk says wrongly that the new name is taken, and another program moves a hard link of the same file to the old
  name, `renameAll()` renames that one too. The result has only one of the two names. Both have the same content.
- `renameAll()` tries 10000 numbers, and one more for each entry. When all are taken, the entries fail with `Exists`.
- An entry of `renameAll()` that keeps its name is a success, also when another program replaced its file during the
  call. `fileIds` then has another id than the caller gave.
- On a disk that ignores case, another program can change the case of a new name at the moment of the rename. The result
  can then have the name in the wrong case.
- During an undo or a change of case, the entry has a hidden name (`.phosphor-` and a number) for a moment. An end of
  the process at that moment, or a disk that hangs or fails, leaves it there.
- When another program takes the name of an entry at that moment, the entry gets a number, or an undone rename keeps the
  old name. `fileName` of the failed result tells its name.
- An empty folder that another program puts at the hidden name during the undo of a new folder can go away. A folder
  with content never does.
- On a disk with no time of birth, a new entry that got the inode of a removed one can look the same. Undo can then
  remove an empty folder or an equal link of another program, or move its file to the trash or to the old name. No
  content is lost.

## Copies

`copyHere()`, `copyTo()` and `duplicate()` copy. The sources stay as they are.

- **Hidden name.** A copy has a hidden name beside its target (`.phosphor-`, a number and the name) until it is
  complete, and only the user can read it. Then it gets its name with a call that never replaces an entry. When another
  program took the name in the meantime, the copy gets a number. A copy of a folder leaves out the hidden parts of the
  other copies that run in this process. A hidden part that the caller names directly is still copied.
- **All or nothing.** When a file in a folder cannot be copied, the folder is not copied. The failure names the file,
  and what the copy made goes away again. The other entries of the call go on. But when the disk is full or read-only,
  or the target folder is gone, each later entry fails too, with no try.
- **The only copy.** A complete copy can fail to get its name, or `cancel()` can come after its last file. It goes away
  then, but only when the original is still there and did not change since the copy read it. Else the copy can be the
  only one, so it stays, also in a move and in its undo. It gets the next free number, and `failures` tells what
  happened to the original. When the disk refuses each name, the copy keeps its hidden name. `hiddenNames` has it,
  and `hasHiddenCopy` is true.
  A copy is complete when it has all of the text. So it also stays when only its rights could not be set, or when the
  disk did not confirm the last flush. After such a fault in a folder, but for the folder itself, the copy is not
  complete and goes away, also when the original is gone.
- **A target that moves away.** When the target folder is not at its path any more, nothing more goes into it, and the
  copies fail with `FolderUnusable`. So no copy lands in a folder that the user just moved to the trash.
- **Another program at the hidden name.** When it puts its own entry there, the copy fails with `ChangedSince`, and that
  entry stays. A new folder must be empty, and it must belong to the user. Then the rights of the others are taken away,
  where the disk can do that. A disk such as FAT can show another owner for each entry. A test file tells that, and only
  then a folder of that owner is allowed. The test file goes away again. When another program replaced it, or when the
  disk gives it another inode number, the entry stays and `reason` tells its name.
- **Disks that number each name.** Some FUSE disks give two hard links of one file two inode numbers. The copy works
  there. When another program puts its own entry at one of the two names at that moment, both names stay, and `reason`
  tells them. Such a disk can forget the number of a file. Then the undo gives `ChangedSince`, and the copy stays.
- **A name that is taken.** `conflict()` gives the data of both files, and that copy waits. Each question takes one
  answer, so a second click cannot answer the next question. Other actions and copies go on. A file onto itself gives no
  question, also through a link or a second hard link. It gets a number, as `duplicate()` does.
- **Links.** A link is copied as a link, with the same text. A relative link can lead to no file at the new place. No
  link in the source is followed.
- **What is refused.** A folder into itself or below itself (`IntoItself`), also through a link or a bind mount. A pipe,
  a socket or a device (`SpecialFile`), which is never opened. A folder with another disk mounted in it (`OtherMount`).
  The top folder of a disk can be copied.
- **A source that changes.** When the size or the time of a file changes while it is read, its copy fails with
  `ChangedSince`. The copy reads a file only up to its size at the start, so a log that grows has an end. The copy
  reads the list of each folder, and then its files. When another program deletes a file between the two, the error is
  `ChangedSince` too, and `SourceMissing` when the entry itself is gone. A file that goes before the read of that list
  is not in the copy, and a file that goes after its own read is in it. A file with the size 0 can still have content,
  as in `/proc`. More than 64 MiB of it give `TooLarge`.
- **Rights.** A copy belongs to the user. It keeps the rights of the source and its time, but never setuid or setgid.
  When its group is another one than before, the group and the others get only the rights that both had. A source with
  an access list gives rights only to the user. The rights are read before and after the content, and the copy gets only
  what both have. A new folder in a folder with setgid gets setgid too, as each new folder there.
- **Attributes.** The attributes of the user (`user.*`) are copied when the disk takes them. Access lists, capabilities
  and the labels of the system are not copied.
- **Large files.** The disk shares the blocks of a copy when it can, as btrfs and XFS do. Holes stay holes.
- **Disks with no safe rename.** A file or a link gets its name there with a second hard link, which replaces nothing
  too. A folder gives `NotSupported`, before its content is read. When the hidden name cannot be removed after that, the
  copy counts as done, and `reason` names the hidden name.
- **Progress.** The files are counted first, and `isTotalKnown` is false until then. There are 10 signals in a second at
  most. At the end, there is a last one. When the first new entry has its name and more entries come, one signal tells
  it at once (`firstNewName`). A replacement does not count, because its name was there before. A folder model can show
  that name as gone for a moment, between the two renames of a "Replace".
- **Stop.** `cancel()` also ends a copy that waits for an answer. The incomplete entry goes away, and a complete one
  stays. The destructor and `std::exit()` stop a copy at the next MiB.
- **Undo.** One call is one step. The copies go to the trash, and none is deleted. One that changed since then stays
  with `ChangedSince`. For a folder, only a change of its own list counts. Without a trash, the copies stay (`NoTrash`).
  A read-only folder stays too (`NoPermission`), because the kernel does not move it to the trash.

These cases stay open:

- An end of the process or a power cut leaves the hidden, incomplete entry. Nothing removes it later. The exit of the
  program can do the same when the removal takes more than 500 ms.
- After a failure, the copy removes only the files that it made, by device, inode and time of birth. A file of another
  program in the hidden folder stays, and so does the folder. `reason` tells the name. FAT can give a file another inode
  during the copy, and then such a part can stay too.
- Another program can delete the original after the last look at it, while the copy goes away again. An incomplete copy
  goes away also when the original is gone.
- A copy does not know the hidden parts of another process. When that one copies into the folder at the same time, its
  incomplete part is copied too, or the copy fails with `ChangedSince`.
- The target folder can move between the last check of its path and the new name. The copy then goes with it.
- Between the last check of such a file, of the test file or of an old hidden name, and its removal, another program can
  replace it. The new one is then gone.
- An empty folder that another program puts at the hidden name can become the copy, or go away. A folder with content
  never does.
- When another program replaces the entry at the new name after the last look at it, the result is that of a complete
  copy. On a disk that numbers each name, a file of the same size also looks like the copy before that.
- The copy does not see a file that comes into a source folder after its list was read. It also does not see a change
  that keeps the size and the time of a file.
- Only the copy of a "Replace" is forced to the disk. After a power cut, or when a disk goes away without an unmount,
  another new file can be incomplete. The source is still there.
- A target folder can have a default access list. It then counts for the copy, as for each new file.
- Two files with the same name in one source folder, but for the case, cannot go to a disk that ignores case. The
  folder then gives `InvalidName`.

## New archives

`pack()` puts entries of the folder into one new zip archive in the same folder. The entries stay as they are.

- **The name.** The call gives the whole name, such as "Projects.zip". A name that is taken gets the next free number:
  "Projects 2.zip". It asks nothing and never replaces a file. `fileNames` has the name that the archive got.
- **All or nothing.** The archive has a hidden name until it is complete, written to the disk and closed. Only then it
  gets its name. After a stop, a fault or a full disk, no archive stays. When a hidden part cannot go away,
  `hiddenNames` tells it. A crash of the program can leave the hidden part (`.phosphor-`), and never an incomplete
  archive with its name. A disk can report an error for the rename and then refuse the look at the name. The complete
  archive can be there then. `newName` of the failure has that name, and the call has no undo step. When another program
  puts its own file in the place of the hidden part, that file can get the name (`ChangedSince`).
- **The failure.** `failures` has one failure. Its `fileName` is the entry of the call, or the name of the archive when
  the fault is about the archive itself. `reason` has the path of the file in the entry. When the name of the call is
  wrong (`InvalidName`) or the folder cannot be used, the call does not begin, and `failures` is empty. `error` and
  `nameError` of the result tell the fault then.
- **A file that changes.** When a file gets shorter, longer or a new time while it is read, the call ends with
  `ChangedSince`. The times of a disk have steps, so a second change in one step stays unseen when the size is the same.
  So does a write into a mapped file that has no new time yet. The archive reads the list of each folder, and then
  its files. A file that goes away between the two gives `ChangedSince` too. `SourceMissing` tells that an entry of the
  call itself is gone. A file that goes before the read of that list, or comes after it, is not in the archive. A file
  that goes after its own read is in the archive. The count before the work does not matter here.
- **Names.** The archive has the exact bytes of each name, and tells that they are UTF-8. `NameNotPackable` refuses a
  name that is not UTF-8 and a name with a backslash, which some programs take for a slash. It also refuses a path of
  more than 65534 bytes. `refusedName` has the name. The files are counted first, so the call finds this before it
  writes.
- **What goes in.** Folders, files and links, with the time and the rights, and with the right to execute. A link goes
  in as a link. `setuid`, `setgid`, extended attributes and access lists do not go in, and holes become zeros. The
  archive has no owner: the fields for it that other programs expect have the number 0. But a link keeps its target,
  and an absolute one can have the name of the user in it, such as `/home/maya/notes`.
- **What is refused.** A pipe, a socket or a device (`SpecialFile`), a mount in the entry (`OtherMount`), and a folder
  that leads back to the desktop folder (`IntoItself`). The hidden part of a copy that runs is left out.
- **Who can read the archive.** The rights are those of a new file. The group and the others get less when they cannot
  read one of the packed entries in its place, also when a folder above it is closed for them. The rights of a file
  count as they are at its read. When the default access list of the folder names users or groups, they and the group of
  the archive cannot read it. While the archive grows, only the user can read it. It stays so on a disk that has no
  files without a name (`O_TMPFILE`), such as NFS, because nothing tells the rights of a new file there.
- **Large files.** The archive uses zip64 for a file of more than 4 GiB and for more than 65535 entries.
- **Undo.** The archive goes to the trash. When another program changed it, it stays, with `ChangedSince`.
- **Progress and stop.** They are as for a copy. A file with a hole counts with its full size.

## New files from templates

`TemplateList` has the files in the folder of the templates (`XDG_TEMPLATES_DIR`), for the entries of a menu.
`makeFromTemplate()` makes a new file from one of them.

```qml
TemplateList {
    id: templates
}

Repeater {
    model: templates.labels
    delegate: MenuItem {
        required property int index
        required property string modelData
        text: modelData
        onTriggered: actions.makeFromTemplate(templates.paths[index], templates.fileIds[index])
    }
}
```

- **The list** has the plain files in the order of their names, 100 at most, and follows the changes of other programs.
  It is empty when the folder is missing, and when it is the home folder. That is how `user-dirs.dirs` turns the
  templates off.
- **The labels** have no extension: "Letter" for "Letter.odt". Where two labels would be equal, both show the full name.
  They are safe to show. Two names can still look equal when they differ only in characters that are not safe to show.
- **Limits.** Folders, links, `.desktop` files, and hidden and backup files are left out. So templates in a subfolder do
  not show, and a folder cannot be a template.
- **The new file** keeps the full name of the template, with the next free number when the name is taken. It has the
  present time and no right to execute, and its owner can write into it. The others get no right that the template file
  does not give them. A folder above the template that is closed for them does not count. Extended attributes do not go
  in.
- **All or nothing.** It has a hidden name until it is complete, as an archive of `pack()`. When another program changes
  the template during the work, the call ends with `ChangedSince`.
- **The result and the undo** are those of `makeTextFile()`. `failures` is empty. The undo moves the file to the trash,
  and leaves a file that the user changed. A disk can report an error for the last step and refuse the look at the name.
  `fileName` then has the name that the file can have, and the call has no undo step.

## Moves

`moveHere()` and `moveTo()` move. The questions, the progress and the hidden names are those of a copy.

- **On one disk.** A move is a rename that never replaces an entry. The rename itself tells if both places are on one
  disk, because two mounts of one disk, or two subvolumes of btrfs, can need a copy.
- **To another disk.** The entry is copied with a hidden name, written to the disk and checked. Then it gets its name,
  and its folder is written to the disk too. Only then the source is removed. It does not go to the trash.
- **The source.** Each file goes only when it is still the one that was copied: the same inode, size and times. Each
  folder goes only when it is empty. What another program changed or added stays. The result is then `SourceKept`. A
  stop or a fault never leaves a file in neither place.
- **An error of a removal.** A disk can remove a part of the source and still report an error. When nothing finds the
  part in the source after that, `outcome` is `OriginalPartial`. The same is true when another program takes a part away
  during the copy or the removal. A part with a new version or another name in the source is there. When the disk also
  refuses the look at the name of a file, `hiddenNames` has the hidden name that the file can have.
- **What is where.** After a failure, `FileActionFailure::outcome` tells it: nothing changed, both are there, only a
  part of the original is still there, or the original is gone. For a part, `isNewComplete` tells if the new one has all
  that is left. It is false when the library cannot know that. Make the text for the user from these values, and not
  from `reason`. One place is only in `reason`: another file came to the name during a move on one disk or to the trash,
  and it did not go back. Its old name is taken, or the disk reported an error for the rename. `outcome` is
  `Unchanged` then. When the disk refuses the look after such an error, `newName` has the name that the entry can
  have. `outcome` is `OriginalGone` with `canOriginalBeThere` for a move on one disk. For a copy with its source, it
  is `BothStay`.
- **The original is gone.** Another program can delete the original just before the copy reads it. A folder then looks
  empty, and the new one has not each file. So for `OriginalGone`, `isNewComplete` tells if the new one has all that the
  original had before the copy. It is also false when the original goes while the copy reads it, when the disk reported
  an error at the last write, and when the disk does not show the new one. It is always false after `copyHere()`,
  `copyTo()` and `duplicate()`, which make no record. An original that only has another name or another place counts as
  there (`BothStay`). So does an entry that another program put at its name, such as a save that makes a new file. When
  the disk does not tell it, such as after a read error, the original counts as gone, and
  `canOriginalBeThere` is true. Do not tell the user then that it is gone. The error `SourceMissing` with
  `OriginalGone` tells that there is no new one: another program took it away, or the copy failed. After a cancel, the
  error is `Canceled`, and `newName` and `hasHiddenCopy` tell if there is a new one.
- **A fault of the disk.** `FileActionFailure::writeError` has the error that the disk of the new one gave at the last
  write, such as `DiskFull`. The new one stays then, because the original can be gone. But a part of it can be lost,
  such as after a power cut.
- **The new one.** `FileActionFailure::newName` is the name of the new one. It can have a number, also after an undo. It
  is empty when there is no new one, or when that has only a hidden name. When another program took the new one away,
  `fileNames` does not have it.
- **The target folder.** `FileActionFailure::targetFolder` tells if the target folder was moved (`Moved`) or deleted
  (`Deleted`) during the action. What the action made in it is in the moved folder then. The library knows it from the
  open folder. A folder in the trash, a new name, and a folder above it that moved count as `Moved` too. After a failure
  with `NotFound`, the library cannot know where the folder is. That is so when an undo cannot open the folder, and when
  the path gives a read error. In that case, the folder can be at its place. The value comes with each failure after the
  new one is complete, also when the reason is another one and when it has only a hidden name. It also comes when a part
  of a copy stays with a hidden name.
- **Times in steps.** The times of a disk have steps, and those of FAT are 2 s long. A second change in one step shows
  no new time. So after the record, and before the read, the move waits until the disk gives later times than those of
  the source. Each change after that shows. A hidden test file next to the source tells the time, so the clock of this
  computer does not count. Most disks need some milliseconds, and FAT needs 2 s at most. When a program gave a file a
  time that is up to 2 s in the future, the wait goes on until that time is over. Later entries of the call normally
  need no wait. `cancel()` ends the wait, and other actions go on.
- **A save during the wait.** After a wait, the source is recorded again. When it changed, the wait can come again. So
  the move takes the new text. When a program saves the file as a new one, `moveHere()` and the undo take the new file.
  `moveTo()` gives `ChangedSince`, because the user saw the old one. A wait takes 5 s at most, and all the waits of one
  entry take 10 s at most. There is no limit for a call with several entries. When a program saves all the time, the
  source stays with `SourceKept`.
- **Times that cannot show a change.** When the clock of the disk stands still for 2.5 s, the source stays with
  `SourceKept`. The next entries of the call do not wait for such a clock again.
- **Times in the future.** A photo of a camera in another time zone can have such a time. So can a file that was made
  while the clock of the computer was wrong. A time that is more than 2 s in the future needs no wait, and its source
  goes as each other one. The library looks at the clock of the disk again directly before the removal, and before each
  file that goes. When the clock is at the first such time, or less than 2 s before it, the rest of the source stays
  with `SourceKept`. A file with such a time and more than one hard link stays, because its change time does not count.
- **A change during the move.** The source is recorded, the content of its files is written to its disk, and then it is
  read and compared, in this order. So the comparison also sees a write of a program that has a file mapped. Directly
  before the removal, the new one is looked at again. When it is gone or replaced, the source stays.
- **Another entry with the name.** Another program can put its own entry at the name before the read, and bring the
  first one back after it. A disk can show nothing of that in the times. So the move also compares what the copy had
  open with the record, before the first byte and after the last one. When they differ, the source and the copy both
  stay, with `SourceKept`. That counts for each file, folder and link in a folder too, and for an undo. The record has
  the name and the folder of each entry, so an exchange of two files in the source is seen too. When `moveTo()` finds
  that the entry itself is another one than that of its `fileId`, the copy goes away again, with `ChangedSince`. It
  stays only when what it has is not at the source any more.
- **A folder that moves out.** Another program, `undo()` or `moveTo()` can move a folder out of the source during the
  removal, or the source itself. The folder keeps the files that it has then, and the removal stops with `SourceKept`.
  When the source itself is at another place, `outcome` is `OriginalPartial` after the first file went, else `BothStay`.
- **A source that is deleted.** When another program deletes the rest of the source during the removal, the move is
  complete. All of the source is gone, as the user wanted it. The open entry tells the library if the source is deleted
  or only at another place. When the disk does not tell it, the result is `SourceKept` with `OriginalGone`. That is so
  on a disk that gives no count of the links of a folder.
- **Hidden names.** `FileActionResult::hiddenNames` has each hidden name that could not go away, also after a stop and
  after a success. When the disk refuses each look, it also has the names that a part can have. The library cannot know
  then if the part is there.
- **Before a move.** The right to remove the source is tested first. Without it, or on a read-only disk, the entry fails
  and nothing changes. A folder with a pipe, a socket or a device fails as a whole.
- **Its own folder.** An entry that is in the target folder already is in `skipped`. It has no question and no undo
  step.
- **Disks with no safe rename.** A move from such a disk, or a move of a folder to it, gives `NotSupported`.
- **Stop.** `cancel()` before the copy has its name leaves the source, and the incomplete copy goes away. After that,
  and before the first file of the source goes, both stay, with `SourceKept`. A removal that began comes to its end. The
  call ends with `Canceled` only when an entry was still to do.
- **Undo.** It is the same move in the other direction, with the old name. It asks nothing and uses no number. An edited
  file goes back with its edits. When the name is taken, or a disk or folder is gone, the entry stays where it is.
  `FileActionFailure::oldFolder` and `oldName` are the folder that the entry goes back to, and its name there. With a
  `newName`, the entry is back there, but something is not as it was. Without one, it is not back, also when `outcome`
  tells that the other one lost files or is gone. `canOriginalBeThere` tells that the disk did not show if the other one
  is gone. When it is back with its old name, complete, and the other one is gone, the undo is
  done, also when another program deleted the other one during the undo. An entry with `SourceKept` is no part of the
  undo. The undo has a thread of its own, with progress and `cancel()`. After a cancel, the entries that did not go back
  are a step of their own, also those of a copy. The next `undo()` takes it.

These cases stay open:

- An undo finds the old folder by its path. When another program moved that folder and made a new one at the path, the
  entry goes into the new one, and the result does not tell it.
- On a disk with one time for both, such as FAT, a save with the same size is not seen when a program then sets the old
  time again. The save is lost with the source. This counts for times in the past and in the future.
- When the clock of the disk jumps during the move, a change with the same size can get the old time again. It is then
  not seen. For a time in the past, the clock goes back to it. For one in the future, it goes to it and back between
  two looks, or it comes to it between the last two looks at a file.
- The kernel sets the time of a write at its start. A write with the same size that begins before the end of the wait
  and ends after the read is not seen.
- Another program can take a part of the source away. When the disk then cannot read all of the rest, or the source as a
  whole gets another place, `outcome` is still `BothStay`. The same is true for a part that comes after the start of the
  move, is in the copy and goes again. After a "Replace", the undo then puts the new entry with that part in the trash.
- A folder that moves out of the source at the moment when a file in it goes loses this file. The new one has it.
- An undo that takes the source back during the removal ends with no failure, because its rename works. The files that
  went before are only in the new one. The move tells it with `OriginalPartial`.
- A union disk, such as overlayfs, can keep the test file on another disk than an old file. The two disks can have
  other steps and other clocks. This was not tested.
- During the removal, the change time (`ctime`) of a file with more than one hard link does not count.
- A program that has the source open can write into it after the last check. The text is then lost with the source. A
  write with the same size and a restored time directly before the removal is not seen.
- A program that has a file of the source mapped can write into it with no sign, from the read to the removal, when the
  disk does not tell it. That is so on a disk in memory (tmpfs), and on a disk that refuses `sync_file_range()`. The
  text can then be lost. On overlayfs, a kernel such as 6.12 accepts the call and does nothing.
- Between the last check of a source file and its removal, another program can replace it. The new one is then gone.
- When another program deletes the new one during the removal of the source, the removal stops before the next file.
  The files that went before are gone. When it deletes only a part inside the new folder, the removal does not see it.
- `isNewComplete` tells nothing about a change of another program inside the new folder. In a very short moment, two
  changes of the source are not seen: a file that comes into a folder after its last read, and a write with the same
  size and time while a file gets its name back.
- The removal needs a hidden name. A disk of the source that takes no new name (no inode left, or a full quota) refuses
  the move with `DiskFull`, and nothing changes.
- A move to another disk loses what a copy does not keep: access lists, capabilities, setuid, and attributes that the
  new disk cannot hold. Hard links become files of their own.
- When a disk refuses to write a folder at once, or gives each name its own inode number, the source stays with
  `SourceKept`.
- The disk of the source can give a file another inode number when the kernel had to forget the file. FAT does that. The
  source then looks changed, and it stays with `SourceKept`. For a large folder on a USB stick, that can come often. It
  was not tested with such a disk.
- An empty folder that another program puts at the hidden name of the copy can go away.
- An end of the process can leave a hidden, incomplete entry, or both the source and the copy.

## Into a folder icon

`copyInto()`, `moveInto()`, `copyPathsInto()` and `movePathsInto()` copy and move into a folder icon of `folder`. The
first two take entries of `folder`, and the other two take paths of any place. The rules are those of `copyTo()` and
`moveTo()`. These come with them:

- **The folder that the user saw.** The icon is a folder or a link to one. `folderName` and `folderId` are the roles
  `fileName` and `fileId` of its row. For a link, both are those of the link, because the row knows no more. When the
  work begins and the name has another entry, or the id cannot be read, the call does nothing and gives `ChangedSince`.
- **Opened once.** The call opens the folder at its start and works only in that one. It reads the text of a link from
  the link that it compared. A relative text counts from the open desktop folder. So a link that gets another target
  during the work changes nothing: all files go to the first folder. No id tells if another folder came to the target of
  the link before the start.
- **The files of `movePathsInto()`.** The call has no ids. So it looks at the paths at once, also while it waits for
  earlier actions, and then moves only these files. A file that another program puts at a path after that stays, with
  `ChangedSince`. So does one that comes to a path that was empty. The look comes a moment after the call, in its own
  thread. An exchange in this moment is not seen.
- **A disk that is mounted on demand.** The first call mounts it. After that, the row can still have the id of the empty
  folder, and the next call gives `ChangedSince`. Then the model reads the folder again, and the row has the new id. The
  same is true when the disk goes away again.
- **A folder into itself** gives `IntoItself`, also through a link, a second mount and a bind mount. The library
  compares the identity of the folders and not their paths. It does this before it writes or moves something of that
  entry. When the entry has another fault too, such as a pipe, the failure can have that one.
- **A link to the desktop folder.** For an entry that is there already, a copy gets a number, and a move puts it in
  `skipped`.
- **Undo.** It works only in the folder that the call had open. When nothing is at the path of that folder any more, the
  undo changes nothing and gives `FolderUnusable`. When the path leads to another folder, it gives `ChangedSince`. The
  link of the icon does not count.

When the call did not begin, `failures` is empty, and `FileActionResult::error` counts for all entries. Else each entry
that is not done has a failure. Two kinds have none: the entries in `skipped`, and the ones that had no turn after a
`cancel()`. This is what the values tell about the folder:

| What happened | `error` | `targetFolder` | `outcome` | More |
| --- | --- | --- | --- | --- |
| The name had another entry at the start | `ChangedSince` of the result | none | none | No `failures`: nothing changed. |
| The icon was gone at the start, or its link led nowhere | `FolderUnusable` of the result | none | none | No `failures`: nothing changed. `folderState` tells why. |
| The folder went away or was exchanged before the first file | `FolderUnusable` | `Moved` or `Deleted` | `Unchanged` | `fileNames` is empty. Each entry has a failure. |
| The same after the first of several files | `FolderUnusable` | `Moved` or `Deleted` | `Unchanged` | `fileNames` has the complete ones. Each other entry has a failure. |
| The same during the copy of the only file | `FolderUnusable` | `Moved` or `Deleted` | `Unchanged` | The copy goes away again. `fileNames` is empty. |
| The same after the copy of a move, and before its original goes | `SourceKept` | `Moved` | `BothStay` | `newName` is the name in the moved folder. |
| The same after the original is gone | `SourceKept` | `Moved` | `OriginalGone` | `newName` as above. `isNewComplete` tells if it has all. |
| A hidden part stays in the old folder | The error that ended the copy, such as `DiskFull` | `Moved` | As in the other rows | `hiddenNames` has the part. |

A folder that another one replaced counts as `Moved` while the old one still exists, because the library follows the
open folder. `NotFound` comes in place of `Moved` when nothing tells where the folder is, such as after its disk went
away. When the folder is deleted with the copy in it, a move whose original is there gives `SourceKept` with `Unchanged`
and no `newName`. When the original is gone too, the error is `SourceMissing`.

### Folders on the same disk

A view moves files into a folder on the disk of the desktop, and copies them into each other one. `SameDiskFolders`
tells which folder icons these are:

- **What it needs.** `folder` is the desktop folder, as for `FileActions`. The app calls `look(folderNames, folderIds)`
  with the roles `fileName` and `fileId` of the folder rows, and again when these rows change. A drag does not wait for
  that, because `names` has the answers that are there.
- **What counts as the same disk.** `moveInto()` can reach the folder with a rename. So both folders are on one mount
  and one device. A bind mount and a subvolume of btrfs are other disks. For a link, the folder behind it counts. A disk
  can refuse the rename also then, such as for a folder with a quota of its own. `moveInto()` copies there.
- **A folder with no answer is missing in `names`,** so the view copies and deletes nothing. This is so for an icon that
  is new or that has another `fileId`, for a folder that cannot be opened, and when no answer comes within a second. A
  late answer still counts.
- **It mounts no disk for an icon.** A disk that is mounted only on demand is another disk while it is not mounted. A
  link whose path goes through a folder of the automounter itself is one too, also when its disk is mounted.
- **A change during the look.** The answer is for the entry that the user saw. When another entry has its name at the
  end of the look, the folder is missing in `names`. A new answer from before the last `look()` or from before a change
  of the mounts does not count, and a new look follows. Until its end, the answer of an earlier look stays, but not
  longer than about a second. `moveInto()` can then find another disk, and it moves the files there with a copy.
- **A disk that hangs** does not stop the interface. Each icon on it keeps a thread until the disk answers, and gets no
  new look before that, also after a change of the mounts. The other icons get their answers from another thread. With
  four such icons, there is no other thread, and all icons that are left have no answer.
- **It follows the mounts.** When a disk comes or goes, the object looks again by itself. It does not see that another
  folder came to the target of a link. The answer can then be old until the next `look()`. `moveInto()` still moves the
  files, with a copy when it must.
- **It looks at the folder and not at the files.** A file or a folder of the drag can be on another disk itself, such as
  a mounted folder. `moveInto()` then copies it, or refuses a mounted one.

## Replace

`FileConflictAnswer::Replace` puts the old entry in the trash, and the new one gets its name. A folder is replaced as a
whole, and it is never merged. The library deletes nothing of the old entry.

- **When it is possible.** `FileConflict::canReplace` is false when the old entry has no trash, or when the disk has no
  safe rename. The dialog then offers only `Skip` and `KeepBoth`. The look makes no trash. An answer `Replace` fails
  there with `NoTrash` or `NotSupported`, and nothing changed.
- **A trash that fails later.** The trash can fail at the moment of the click, such as on a full disk. The entry then
  has a failure, and the old one stays at its name.
- **The answer is for two entries.** It counts only for the old and the new entry that the question showed: the same
  file, size and time of each one. When another program changed or replaced one of them since then, nothing goes, and
  `conflict()` comes again with the new data. That is so after an answer for all files too. The later files then ask
  again. A call with ids does not ask again for another new file. It gives `ChangedSince`. A change that leaves the
  size and the time as they are gives no question, and neither does a change deeper in a folder. The old entry then
  goes to the trash with that change.
- **An old entry that goes at that moment.** When another program deletes the old entry just before it goes to the
  trash, the disk does not tell where it is. The new entry then stays at its place, with the error `ChangedSince`.
- **Order.** For a copy, the new entry is complete before the old one moves. When the new one then cannot get the name,
  the old one goes back to it. When another program took the name, the old one stays in the trash.
- **A name that nobody can see.** A disk can report an error when the new entry gets the name, and then refuse the look
  at it. The way back of the old entry shows the end then. When it gets its name back, the new one did not get it. When
  the name is taken, `newName` has it, and `replacedAt` has the place of the old one.
- **Where the old entry is.** `FileActionFailure::replacedAt` has the path of the old entry in the trash when it did not
  get its name back and no undo can bring it back. The library looks in the trash before it tells the path.
  `replacedState` tells what the look showed:
  - `InTrash`: the entry is at the path.
  - `CanBeInTrash`: no look told where the entry is, such as after a read error, or `emptyTrash()` works on it at that
    moment. That is so too when the trash is not at its place, such as when its disk is not mounted, or when another
    program removed the whole folder of the trash. There is no path when `emptyTrash()` could not give the entry its
    name back. Its result told the new or the hidden name.
  - `NotInTrash`: the library opened the trash, and the entry is not there any more, or another file has its name. There
    is no path.
  - `NotTold`: the entry has its name, or the next undo can bring it back. The value is the same when another program
    put its file at the name just before the move. Only `reason` tells the place of that file.
- **A complete copy stays.** The library removes a copy that did not get the name only when it read the source again
  and found no change. When the source is gone or changed, the copy gets a name with a number. That does not depend on
  the place of the old entry.
- **What is refused.** In each of these cases, nothing changed:
  - The source is in the folder to replace, or is that folder (`InsideReplaced`). That counts through a link or a bind
    mount too.
  - A later entry of the same call is in the folder to replace, or is that folder (`NeedsReplaced`). `reason` has its
    name.
  - A trash of the user is in the folder to replace, or is that folder (`TrashInReplaced`).
  - Another disk is mounted in the folder to replace (`OtherMount`), or a part of the folder cannot be read. That counts
    only when a bind mount or a btrfs subvolume can lead to the source or to a trash, because the library then looks at
    the whole folder first. A cancel stops that look.
  - The disk has no safe rename (`NotSupported`). A second hard link is no way out, because the old name then goes
    with a call that can remove the file of another program.
- **Itself.** A file never replaces itself.
- **Undo.** First the library looks for the old entry in the trash. When it is not there any more, the undo changes
  nothing for this entry, and the new one stays. The failure has `NotInTrash` and `Unchanged`. That is so too when the
  look fails, when an `emptyTrash()` could not give the entry its name back, and when an `emptyTrash()` of this process
  works on it. It is so too when the trash cannot be used, such as a link in its place or a trash with no right to
  write. `replacedState` is `InTrash` then when the old entry was seen there. The step of the undo is gone then, and the
  next `undo()` takes the action before it.
- **The two parts of the undo.** The new entry goes back, or a copy goes to the trash. Then the old one comes from the
  trash. When the first part fails, the old one stays in the trash. When only the second part fails, `outcome` is
  `OriginalGone`, because the new entry went back. That is so too when the old one came back only in part (`isPartial`),
  after an `emptyTrash()` that failed.
- **`emptyTrash()` during the undo.** Another `emptyTrash()` of this process never deletes the old entry while its undo
  runs. It deletes all other entries first, and then it waits for the end of the undo. When the entry is in the trash
  after that, it stays there, with the error `UsedByUndo` in the result of `emptyTrash()`. `cancel()` ends the wait. An
  undo never waits for `emptyTrash()`. The library knows this only while the program runs.
- **A save during the undo.** A program can save the old file directly after it came back. The undo is done then, and
  the saved file stays.
- **An undo with no target folder.** When the folder is not at its path any more, nothing goes back. The result has a
  failure for each replaced entry, with its `replacedAt`.
- **No undo.** When the trash was emptied before the new entry had the name, the Replace has no undo, and `reason`
  tells it. A move with `SourceKept` and `BothStay` has the undo of a copy.
- **After a failure.** `newName` is empty when the new entry got no name, and has a number when a complete copy stays.
  When the undo of a move brought back only the new entry, it is the name of that entry in its old folder.
- **A target folder that moves.** When the user moves or deletes the target folder while the question waits, the answer
  changes nothing. Each entry has a failure with `FolderUnusable`, and `targetFolder` tells what happened. When the
  folder moves after the old entry went to the trash, the old entry goes back into the moved folder.

These cases stay open:

- The old entry goes and the new one comes in two steps. When the process stops between them, no entry has the
  name, and no message tells it. The old entry is then complete in the trash, with its info file. After a copy, the new
  entry is complete with a hidden name (`.phosphor-` and a number). After a move on one disk, it is still at its old
  place. An end between the two parts of an undo has the same effect.
- After a power cut, the disk decides what is there. Before the old entry goes, the library forces the content of a new
  copy to the disk. It does not force the list of the trash or the info file. So the old entry can be without its
  origin.
- When the user or another program empties the trash between the two steps, the old entry is deleted with the rest.
  The result has no error then, because the new entry is there.
- On a disk that ignores the case of names, the old entry can have the same name with other capital letters. After a
  Replace and its undo, it has the spelling of the new one.
- When another program empties the trash between the look of an undo and the way back of the old entry, the new one is
  gone from the name, and no old one comes. The result is `NotInTrash` with `OriginalGone`.
- When another program puts its own file at the place of the old entry in the trash at that moment, that file comes to
  the name and stays there. The result is `ChangedSince`.
- The library knows the disk of the old entry only by its device number. When another disk is mounted at the same path
  with the same number, and its trash does not have the entry, `replacedState` is `NotInTrash`.
- A folder can have a device number of its own, such as a btrfs subvolume and maybe a folder on some overlay disks.
  After the Replace of such a folder and an `emptyTrash()`, the undo cannot see that the old entry is gone.
  `replacedState` is then `CanBeInTrash` and not `NotInTrash`. The undo changes nothing, and no file is lost.
- An `emptyTrash()` with an older list can give the old entry a hidden name and fail to give its name back. When the
  disk also refuses the look at the hidden name, the library does not know which entry has it. `replacedState` can then
  be `NotInTrash`, although the old entry is in the trash with the hidden name.
- The undos of one object run one after the other. An `emptyTrash()` can delete the old entry of an undo that waits for
  its turn. That undo then changes nothing, and its failure has `NotInTrash`.
- All hard links of a file are one file for `emptyTrash()` and an undo. While an undo uses one of them, another one in
  the trash stays there too, with `UsedByUndo`. The next `emptyTrash()` can delete it.
- A program that has a file of the old entry open can write into it later. That text is then in the file in the trash.
- A file that another program saves directly after the rename of a move looks as another source. It goes to the old
  folder, and `reason` tells its name.

## Clipboard

`FileClipboard` has the rules of cut, copy and paste. It does not touch the clipboard itself:

```qml
FileClipboard {
    id: files
    actions: desktopActions
    // Empty contents take the last ones away.
    onOffered: (contents, isUpdate) => isUpdate ? clipboard.replaceOwn(contents) : clipboard.write(contents)
}
// For each new content of the clipboard, also when it has no files. The number only grows:
// files.setContents(number, {}), and then files.setContents(number, contents)
```

- **Formats.** It reads and writes `x-special/gnome-copied-files`, `text/uri-list` and `application/x-kde-cutselection`.
  The rules come from the sources of Nautilus, Nemo, Thunar, libfm-qt (PCManFM-Qt), KIO and KCoreAddons. A fourth format
  tells that a content is its own one.
- **Files of another program.** The content is data, so one bad entry refuses the full list, and the log tells why. An
  entry must be a `file:` URI of this computer with an absolute path. It must have no `.` or `..` part, no NUL and no
  wrong escape. The limits are 10000 files and 4 MiB for each format.
- **Cut or copy.** It is a cut only when a format says so, and no other one says that it is a copy or names other files.
  Else a paste copies.
- **A paste is an action.** `paste()` is `copyHere()` or `moveHere()`. `pasteInto(folderName, folderId)` is one of the
  four calls into a folder icon. The questions, the results and the undo are the same. A paste replaces no file, starts
  nothing and approves no app link.
- **The present content counts.** A paste takes what the clipboard has at that moment. While a new content is not read
  yet, `paste()` gives `NoFiles`. After `cut()` and `copy()`, only a content with a larger `number` counts.
- **Only the move removes an original.** After a paste of a cut, the programs above change only the clipboard: they
  clear it or write it again. None of them removes the originals.
- **A cut works once.** While its paste runs, `paste()` gives `CutIsUsed`. After it, a cut of another program still
  gives this, and a cut of `cut()` gives `NoFiles`. This is for the content and not for its text. A new cut of the same
  files has another `number` and works again.
- **After a failure or a stop.** The files that stayed can be pasted again with the next `paste()`: the ones that
  failed, the skipped ones, and the ones after a stop. Four kinds are not among them. A file that is gone, or can be
  gone after a fault of the disk. A file with a complete copy that is still there (`SourceKept`, or `hasHiddenCopy`), so
  that a second paste makes no second copy. A folder of which a part is gone (`OriginalPartial`). A file with
  `ChangedSince`, because another file can be at its name. That is so too when only the old file of a "Replace" changed
  at that moment. The user can cut it again. When the whole `pasteInto()` gives `ChangedSince` with no `failures`,
  nothing moved, and all files can be pasted again.
- **A cut of the own folder.** `cut()` takes the `fileId` of each file, and `pasteInto()` moves only that file. A file
  that got a new name with `rename()` or `renameAll()`, or went away with `moveToTrash()`, is not cut any more. Another
  folder of `actions` ends the cut. After the paste, `offered()` gives the files that stayed, or an empty content. So
  other programs do not see old paths. When the clipboard has another content at that moment, this comes only when the
  cut comes back, such as from a history.
- **A cut and a paste in the same folder.** Nothing moves. A cut of `cut()` ends, and the `id` is 0 with no error. For a
  cut of another program, a move runs that puts all files in `skipped`, and the cut stays. That is so too for
  `pasteInto()` with a link to the folder of `actions`.
- **A content of another program stays.** `isUpdate` of `offered()` is false only after `cut()` and `copy()`. Else, the
  app must write the contents only when the clipboard still has the last ones of this object. The news of another
  content can be on its way. `offered()` comes only after `cut()` or `copy()`, or while the clipboard has the content of
  this object.

These limits stay:

- The undo of a new entry or of a copy, and a `moveTo()` without this object, do not end the cut of a file. Its old path
  stays on the clipboard. The paste of `cut()` then fails for this file and moves no other one. Another program that
  pastes takes what is at the path.
- When `actions` gets another folder, a rename or a move to the trash in the old one can still have no result. The undo
  of a rename can work in the old one too. Each ends the cut of a file with the same name in the new folder. The user
  can cut it again.
- A cut of another program has no file ids. `paste()` moves the file that is at the path when its turn comes, and
  `pasteInto()` the one that is there a moment after the call.
- After a paste of a cut of another program, the clipboard keeps the old content. This library does not clear it.
- The format for files of a sandbox (`application/vnd.portal.filetransfer`) is not read. A program in a sandbox that
  gives only this format gives `NoFiles`.
- A history of the clipboard can give an old cut of another program again. It has a new `number`, so its paste moves the
  files that are at the paths then.

## Files for browsers in a sandbox

A program in a sandbox cannot open a path that it gets from a drag. Browsers and programs built on them can ask for the
files in another way. GTK and Qt programs gain nothing from it: GTK takes the list of the paths when a drag has both,
and Qt does not read this format. `FileShare` gives the files of one drag to the interface
`org.freedesktop.portal.FileTransfer` of the desktop portal. The portal gives a key for them, and a program that has the
key can read the files. The key is the content of the format `application/vnd.portal.files`:

```qml
FileShare {
    id: share
    folder: files.folder
    onKeyReady: (id, key) => root.setKeyOfDrag(id, key)
}
// At the start of the drag. 0 means that these files cannot be shared.
// const id = share.prepare(fileNames, fileIds)
// When the pointer leaves the windows of this program: share.share(id)
// When a program asks for the key before keyReady(): share.waitForKey(id, 20)
// At each end of the drag: share.end(id)
```

`DesktopIcons` of phosphor-shell-desktop does these calls itself, when it has this object as `fileShare`.

- **All files or none.** Each entry must be a regular file with its `fileId` and a name in UTF-8, and `kMaxSharedFiles`
  (200) is the most. There is no key at all for a folder, a link or a `.desktop` file. The same is true for a file that
  the user cannot read, or that another file has replaced.
- **Only a read.** The portal gives no right to write. It gets open files and not paths, so it looks at the files of
  the check and at no others. What it keeps are the paths: see the limits.
- **Nothing goes out before `share()`.** `prepare()` opens the files and asks for an empty transfer. So the key needs
  only one more answer of the portal for each message of files, and `keyReady()` comes when the portal has all files.
- **The files go in messages of 16,** one after the other, because a message bus can allow no more for one message.
- **`end()` stops the transfer,** also when the portal answers only after it. Nobody can use the key after that.
- **Without a portal, there is no key.** `failed()` comes for a portal that is not there, that has no such interface,
  or that does not answer in 2 s. The app needs no message for the user.
- **One call can wait.** `waitForKey(id, limitMs)` is for a program that asks before `keyReady()`. It waits until the
  portal has all files or the share has failed. The thread of the caller makes no call to the portal, and it runs no
  event loop. When the time is over, it gives an empty key, and the drag gets no key any more. It returns at once before
  `share()` and after a failure.

These limits stay:

- `end()` does not take the access away. A program that used the key can read the files until the user logs out.
- The portal remembers the path and not the file. So a program with the key gets another file when that one took the
  path before the first use of the key. After that, such a program can still read each file that gets the path, until
  the user logs out.
- The key is not bound to the target of the drag. Each program on the message bus of the user that gets the key can use
  it.

## Trash

The trash follows the trash specification 1.0 of freedesktop.org, so other programs show the same entries.

- **Place.** An entry on the disk of the home goes to `$XDG_DATA_HOME/Trash`. On another disk, it goes to
  `.Trash/$uid` at the top of the disk, or to `.Trash-$uid`. `.Trash` must be a real folder with the sticky bit. The
  folder of the user must be a real folder that belongs to the user. On another disk, no other user may write into it.
- **No trash.** `NoTrash` tells that there is no such place. The entry stays. It is never copied to another disk and
  never deleted. A network disk has no trash, because each look would hang while its server is away. A file
  system of the kernel, such as `tmpfs`, has one only when it holds the home. A link in place of the folder `Trash`
  gives `NoTrash` too.
- **Several entries.** `moveToTrash()` is one step for undo. An entry that fails does not stop the others.
- **Order.** The info file comes first and reserves the name. Then the entry moves with `RENAME_NOREPLACE`. When the
  entry did not move, the info file goes away again.
- **Entries that are not sure.** The info file has the last line `X-Phosphor-Unsure=true` until a look proves that the
  right entry is in the trash. The line stays when the disk fails, when a wrong entry cannot go back, or when the
  process ends before the look. After an error of the move, the library trusts no error code and looks at both names.
  The info file goes only when the entry is at its old name and the name in the trash is free. `listTrash()` counts such
  an entry. `emptyTrash()` does not delete it, also after a restart. Each call has a failure (`OtherError`) with its
  name, and `reason` tells its path. The specification lets other programs ignore the line. So another file manager
  shows the entry with its old place, can bring it back, and can delete it. When another program empties the trash, the
  entry goes too.
- **Read-only folders.** The kernel does not move a folder without the write right into another folder. It gives
  `NoPermission`, and the action does not change its rights.
- **Undo.** Each entry gets its old name back, and then its info file goes. When the name is taken, the entry stays in
  the trash (`Exists`). When it is not in the trash any more, or `emptyTrash()` takes it away at that moment, the undo
  gives `NotInTrash`. A program can save the file directly after it came back. The undo is done then, and the saved file
  stays.
- **Empty in two steps.** `listTrash()` reads the trash of the home and that of the user on each other disk that is
  mounted now. Its result has the `count` for the question to the user. `emptyTrash(id)` deletes only the entries of
  that list. What came later stays. It has no undo, and it does not ask.
- **Size.** The result of `listTrash()` also has the `size` of all files of the list, but only when `isSizeKnown`.
  There is no size when a part or the list of the disks cannot be read, when a trash does not open, when another disk
  is mounted in an entry or would be mounted on demand, when a file has more than one hard link, or when the count
  takes longer than 2 s. So a size is never that of only a part, and never too large because a file keeps another
  name. The count follows no link. What other programs write into the trash during the count can be missing. A file
  that they move during the count can be missing too, or count twice. The size is that of the files. A disk frees less
  when it compresses files or shares their blocks, and for a file with holes.
- **A trash that does not open.** With no right to open it, the trash of the home is in `failures`. A trash on another
  disk is not, and neither is a link in place of a trash, so only the missing size shows it. A disk that the user may
  not enter, such as `/boot`, counts as one with no trash.
- **The list.** Only the newest list of the same `FileActions` counts, and only once. Another id gives `UnknownList`,
  and nothing is deleted. No two objects of a process give the same id. The list keeps no folder open, so the disk can
  be unmounted while the user reads the question.
- **What counts as the same entry.** The place, the name, the file and its info file must be those of the list. An entry
  that left the trash and came again has a new info file. It stays, with `ChangedSince`. An entry with no info file
  counts only while it still has none.
- **What empty leaves.** Empty follows no link, and enters no disk that is mounted inside. An entry with such a mount
  gives a failure. Only `files` and `info` change. An info file with no entry does not count and stays, because another
  program can be about to move its entry. It blocks no move.
- **A part.** When an entry stays and files of it are gone, its failure has `isPartial`, also when an earlier call
  removed them. So does an entry that another program took during its removal. An undo that brings back a part gives
  `PartlyRemoved`. Only the process that emptied the trash knows this.
- **A part that the disk does not find.** A disk can delete a file and tell that it was not there. The file counts as
  gone when a look found it before and a look finds nothing after. When the look before fails, nothing tells it, and
  `isPartial` can be false although a file is gone. On NFS, a file that another program moved away at that moment counts
  as gone too.
- **A trash that moves away.** Before each entry, empty opens the trash again from its path. When another folder is
  there, it stops in that trash with `ChangedSince`. Each entry that it did not come to is in `failures`.
- **What the failures of empty tell.** `isInTrash` is true when a look after the failure found the entry in the trash,
  at its name, or at the new or hidden name that the `reason` tells. When it is false, the entry can be gone or can
  still be there. `isUnsure` is true for an entry that is not sure to be trash. `UsedByUndo` tells that an undo of a
  "Replace" used this file at that moment. The entry stays, and the next call can delete it.
- **Full disk.** The private name needs a small new info file. When there is no space, a file goes directly, and then
  the folders try again. A folder goes directly only when nothing else gives space. An undo of this process does not
  take an entry that goes directly.
- **Rights.** A folder of the user in the trash gets the rights that its removal needs. No other rights change.
- **Beside the other actions.** Empty has a thread of its own, so a new folder does not wait for it. `progress()` counts
  the entries, 10 times in a second at most.
- **Stop.** `cancel()`, the destructor and `std::exit()` stop it at the next file. What is deleted stays deleted, and
  the rest stays in the trash with its origin. After `cancel()`, `failures` has the entry that it stopped.
- **State.** `TrashState` counts the entries in `files`. It follows other programs and disks that come and go.
  A trash that cannot be read counts as nothing.

Other programs can change the trash at the same time. These cases stay open:

- Another program can replace an entry between the look at it and its move to the trash. The new one goes back to its
  name. When that name is taken again, the new one stays in the trash, and `reason` tells its name there.
- Another program can put its own entry at the name in the trash, between the look of an undo and the move back. That
  one then has the name in the folder and stays there, and the undo gives `ChangedSince`. The same result comes when a
  program saves the file at that moment and moves the old one to another folder as a backup. The library cannot tell
  these two apart. No file is lost.
- An end of the process between the info file and the move leaves an info file with no entry. It counts as nothing.
- An end of the process during the undo can leave an info file with no entry too.
- A move that was right can leave an entry that is not sure:
  - when the process ends between the move and the look at the entry
  - when the disk does not take the last change of the info file, or the process has no file descriptor left
  - when another program writes to the info file before its last change
  - when an `emptyTrash()` with an older list works on the entry at that moment
- When the process ends just after empty gave an entry its hidden name, the entry counts as not sure. It then stays in
  the trash with that name. The same is true when the disk reports an error for the hidden name and the library cannot
  see that only this name is left. An info file with the hidden name and no entry can then stay too.
- A disk can delete an entry and still report an error. The entry counts as deleted when a look proves it. When no look
  can tell, `isInTrash` is false, and the `reason` tells that and the error of the disk. The info file then stays,
  because the entry can still be there. On NFS, there is often no proof, and for a
  file never.
- When the file goes away during a move to the trash, an info file with no entry can stay. It can also stay after a
  move that failed while an `emptyTrash()` with an older list worked on an entry with the same name.
- When the `emptyTrash()` of another process hides an entry at the moment of the looks after a move with an error, the
  name in the trash looks free. When the right entry is then at its old name, the info file goes. The entry in the trash
  has none then, and the next empty deletes it. In one process, the info file stays.
- When the info file cannot be read, empty leaves the entry. With no right to read it or a file above 64 KiB, the entry
  stays at each call.
- An entry of another program with no info file can take the name in the trash at the moment of a move. It can then keep
  the new info file with the wrong old place, and it counts as not sure.
- While empty works on an entry, the entry has a hidden name (`.phosphor-` and a number). An end of the process at that
  moment leaves it in the trash with that name and with its info file. A folder can then have only a part of its files,
  and nothing tells that later. On a full disk, this can happen at the old name.
- When the program or the object ends while empty works on a folder, no result comes. When another entry has the name
  of the folder by then, the folder gets a number, and nothing tells it. When the disk gives it no name again, the
  hidden name stays, and at most a warning in the log tells it. The next `listTrash()` counts such an entry as a normal
  one.
- An end of the process while an entry gets its hidden name can leave a second info file, with the hidden name. It has
  no entry, and nothing removes it.
- An info file goes only when it is the one that the library made or read. When another program replaced it, the file
  stays, and the `reason` of a failure tells its name. After a success, or when the move goes on with another name or in
  another trash, nothing tells it. Between that check and the removal, another program can still replace it, and the new
  one is then gone.
- On a disk with no safe rename, an entry gets its hidden name with a plain rename. The name is random and was free just
  before. When another program puts a file at that name in between, that file is gone.
- When empty cannot remove an entry or is canceled, the entry gets its name back. When that name is taken, it gets a
  number, such as "trip 2", and its info file gets that name too. The entry keeps the hidden name when
  the disk has no safe rename or no space, when it reports another error, or when 1000 names are taken. It also does
  when another program changed the entry just before and its name is taken. The `reason` of its failure tells the new
  or the hidden name. When the entry came just then, its info file can be a copy of the one of the entry before, or
  tell no old place. It then counts as not sure.
- After a removal that failed, the info file has the same text as before. It is a new file with the rights 0600.
- Empty knows an entry and its info file by device, inode and time of birth. On a disk with no time of birth, a new
  entry looks the same when it has the name and the inode of the old one, and its info file the inode of the old info
  file. It then goes. FAT can give a file another inode later. Such an entry stays with `ChangedSince`, also at an undo.
  A new list takes it.
- Some systems refuse very long paths, for example AppArmor above 8192 bytes. The hidden name can make a path in a very
  deep folder too long. The folder then stays with a failure, and files of it can be gone (`isPartial`).
- On a full disk, a file goes with two calls, a check and a removal. Another program can replace the file between them,
  and the new one is then gone.
- Another program can move a folder out of the trash while empty deletes what is in it. Empty stops when it comes back
  out of that folder, and the files that it deleted until then are gone. The failure has `isPartial`.
- Another program can move the whole trash away. The entry that empty works on at that moment still goes.
- The info files are not forced to the disk. A power cut can leave an entry without its origin.
  The line of an entry that is not sure can be lost too, and empty then deletes the entry.

## App links

A `.desktop` file can start any program, and it selects its own name and icon. So it starts nothing before the user
allowed it. The only exception is a link to an app of the system.

- **Approval.** An approval is for the whole content of the file, as a SHA-256. When one byte changes, the approval does
  not count any more. A file with the same content has the same approval, also with another name or in another folder.
  When a command uses `%k` or `%c`, the approval is also for the path of the file and the name of the app. Then another
  file name, folder or language needs a new approval. The executable bit plays no role, because an unpacked archive can
  bring it.
- **Question.** `inspect()` gives the command as it would start, as a list and as one safe text, and a token for the
  answer. `allow()` approves only what `inspect()` read, and else fails with `ChangedSince`. The text shows a character
  that has no visible form as an escape, such as `\u{200B}`. The same is true for each combining mark after the fourth
  on one letter. Each action is in the list with its command. An action that
  cannot start has its `error`. No action starts that is not in the list.
- **Start.** `launch()` opens the file one time and reads it one time. The check and the start use these bytes.
- **Apps of the system.** A symbolic link to a `.desktop` file that only root can change needs no approval. The library
  judges the file that the link leads to: root owns the file and each folder on its path, and nobody else can write
  them. A sticky folder that others can write counts when this user cannot write there. The file must be an entry of
  `applications` in `$XDG_DATA_DIRS`. `$XDG_DATA_HOME` never counts. In case of a doubt, the user must approve. Its `%k`
  is the path of that file, and not of the link. A copy of the file is no link and needs an approval. The rule is off
  when the shell runs as root. The search goes 8 folders deep and looks at 100000 entries. A link to a file behind these
  limits needs an approval.
- **Store.** The shell gives the path of the store. The file has the mode 0600 and at most 4096 approvals. A new one
  then takes the place of the oldest. A repeated `allow()` makes an approval the newest one. A lock file beside it lets
  several programs use one store. A store allows nothing when it is damaged, cannot be read or comes from a newer
  version. The same is true when it belongs to another user, or when others can write it. The library does not write
  over such a store. `reason` tells the fault, also after `inspect()`. When another program holds the lock for 2 s, the
  call fails. When an approval cannot be saved, it does not count. Some disks give a file another owner or other rights.
  Then `allow()` fails with `StoreUnusable`, and the store stays there but allows nothing. `storeError` tells why the
  store cannot be used, for a text for the user: `NoPermission`, `ReadOnlyDisk`, `DiskFull` or `OtherError`.
- **Command.** The library reads `Exec` as the Desktop Entry Specification says, and never uses a shell. A line that
  breaks the rules gets a second reading, because Wine and others write such lines. There, a quote can start inside an
  argument, and outside quotes a backslash can escape a space or a special character. The launcher reads each line in
  the same way. When a file has a key twice, the first one counts. `command` and `commandText` have the words that
  start, and `hasFaultyLine` tells that the line breaks the rules.
- **Refused commands.** `InvalidCommand` is the error for a line with no program, a NUL character, bytes that are not
  UTF-8 or more than 4096 bytes. A program is a name in `PATH` or an absolute path, and it has no `=`. The library reads
  the first 32 actions of an app.
- **Field codes.** The values of `%c`, `%i` and `%k` are arguments, and nothing reads them again. They can add 16384
  characters to a command. In a line that breaks the rules, they count only as arguments of their own, and the library
  leaves out each other code. A line with longer values counts as one that breaks the rules.
- **Program.** It starts in the folder of `Path`, or else in the home folder. It gets no open file but the standard
  ones. It gets the environment of the shell without the names in `removedVariables`. `WAYLAND_SOCKET` and the variables
  of the service manager (`NOTIFY_SOCKET`, `LISTEN_*`, `WATCHDOG_*`) never get there. The activation token is only in
  its environment. An app link that has only a D-Bus name does not start.
- **Terminal.** `Terminal=true` uses `terminalCommand`, or else `xdg-terminal-exec`, or else `$TERMINAL`. With
  `terminalCommand`, such as a program and `-e`, the shell states that this program starts exactly the words that
  follow. Some terminals divide or change the words. So a terminal of `$TERMINAL` that the library does not know gets
  only a command of one plain word. Else the error is `NoTerminal`.
- **New links.** `makeAppLink()` copies the file of an app that the user selected, and approves the bytes that it wrote.
  A source outside of the application folders gets no approval. `makeLocationLink()` takes an `http` or `https` address,
  a `file` address of this computer or an absolute path. It refuses each other address, and also a control character.
  The URL can have 4096 bytes.
- **Undo.** `FileActions::undo()` does not take back a new app link or a new location link.

The shell must do its part:

- Give the same path of the store to `DesktopFolderModel` and `AppLinks`.
- Show the whole command as plain text with line breaks, and never cut it. Tell the user when `hasFaultyLine` is true.
  Show the command of each action too, the
  working folder, and that the app runs in a terminal.
- Give the icon only to the loader of the icons, and never to `Image.source`. It can be an address.
- Call `allow()` only after a click of the user on the question. The library cannot see a click.
- Call `makeAppLink()` only for an app that the user selected in the list of the apps, and never for a path that was
  dropped. It asks no question.
- Show `reason` for `StoreUnusable`. For example, a backup can bring the store back with other rights, and then no app
  link starts until the user corrects the store.
- Name the variables in `removedVariables` that the shell set only for itself, such as `QT_WAYLAND_SHELL_INTEGRATION`.

These cases stay open:

- Another desktop can read other words in a line that breaks the rules. The question shows the words of this library.
- An approval is for the content of the file. The program that it names, a script in its arguments or `PATH` can change
  later, and the approval still counts.
- `xdg-terminal-exec` selects the terminal. The library does not know how that terminal reads the command.
- A program that runs as the user can write the store. The approval protects from files that come from elsewhere, and
  not from such a program. When it writes the store without the lock file during an `allow()`, its change is lost.
- The name and the icon of an app link are the choice of the file. Letters of two scripts can look the same, also in the
  text of the command. Letters of a script from right to left can change the order that the user sees.
- `inspect()` looks up the program in `PATH`, and `launch()` does it again. The result can be another one.
- A start is a success when the system started the program. A program that then ends with an error gives no error here.
- An entry of a system application folder can be a link of root through a folder of the user. Then the user can select
  another file of root for it.
- When the write of a new link fails, the library removes the incomplete file, but not a file that another program put
  there. Between that check and the removal, another program can still replace it, and the new one is then gone.

## Links to installed apps

`DesktopFolderModel::appIds` has the installed apps that have a link in the rows. `fileNamesOfApp()` gives the files,
and the role `appIds` gives the apps of one row.

- **Id.** An id is that of the Desktop Entry Specification, with its extension: `kde/b.desktop` in an application folder
  has the id `kde-b.desktop`. The file on the desktop can have any other name. An id of `phosphor-shell-launcher` is the
  same one with one `.desktop` less at the end. So always add one to it, and always remove one from `appIds`. The file
  `org.example.desktop.desktop` has the id `org.example.desktop` there.
- **What counts.** An app link counts when `Name` (with no language), `Exec`, `Path` and `Terminal` are those of the
  installed app. So a link of `makeAppLink()` counts, and so do a copy of the file and a symbolic link to it. The file
  name, the approval and the other keys play no role. A copy still counts when an update of the app changes only its
  translations, its icon or its actions.
- **What does not count.** An app link with another command or another name does not count, also when it has the file
  name of the app. When the user has a file of their own for an app in `$XDG_DATA_HOME`, only a link that is equal to
  that one counts. An app with `Hidden=true` is not installed.
- **Several apps.** Two installed apps can have the same values. A link then counts for both of them.
- **Several links.** `moveAppLinksToTrash()` takes a list, and one undo brings all of them back. With all names of
  `fileNamesOfApp()`, no link to the app stays in the rows. A hidden file stays while `showHidden` is false.
- **Check before the move.** It reads the installed app and each file again. A file that is no link to the app at that
  moment stays, with `ChangedSince`. So does each file when the app is not installed. When another program writes into
  the file during the move, the file goes back. For the rest, the rules of `moveToTrash()` count. Without a trash, the
  link stays (`NoTrash`).
- **New apps.** The model reads the application folders at each scan of the desktop folder that finds an app link. It
  does not follow them. So call `refresh()` when the list of the installed apps changes.

These cases stay open:

- After an update that changes `Name` or `Exec`, an older copy does not count any more. "Add to desktop" then makes a
  second link.
- The entry is a symbolic link to another file, and another program puts a link to the app at its name only while the
  library reads it. The library sees this for a file, and not for a symbolic link. The symbolic link then goes to the
  trash, and an undo brings it back.

## Open and Open with

`FileOpener` follows the MIME applications specification 1.0.1 and the Desktop Entry Specification of freedesktop.org.

- **Default app.** The files `$desktop-mimeapps.list` and `mimeapps.list` count in the order of the specification: the
  settings of the user, those of the system, and then the application folders. A default counts when its app is
  installed and opens documents. Without one, the first associated app counts. The parents of a type (`text/plain` for
  `text/x-csrc`) come after the type itself.
- **Default with no association.** The specification asks for an association of the app with the type. KDE and GLib do
  not ask for it, and neither does this library. Else a choice that the user made in another program would not count. So
  an app under `[Default Applications]` is a default and is in the list of apps, also when the same file removes its
  association. When a file with more weight removes the association, the default does not count.
- **Associations.** They come from the `MimeType` keys, and not from `mimeinfo.cache`, which can be old. A removed
  association counts for its type only. The app can still come from a parent of the type, as the specification says.
- **Apps.** An app has an id, and an id is never a path. An app with `Hidden`, or whose `TryExec` is missing, counts as
  not installed. So does an app whose command takes no document. `NoDisplay` and `OnlyShowIn` keep an app out of the
  lists, but not when it is the default app. An app for another desktop is the default only when a file names it.
- **Lists.** `apps` has the apps for the type, with the default app first. `otherApps` has each other app that opens
  documents. With several entries, `apps` has the apps for all of them. `mimeType` is empty when the types differ, and
  then there is nothing to set a default for.
- **Start.** The reader of `phosphor-desktop-launch` reads the command. The command takes one document at a time (`%f`,
  `%u`) or a list (`%F`, `%U`). `%f` and `%F` get absolute paths, and `%u` and `%U` get addresses. There is no shell.
  The environment, the open files, the working folder and the terminal are as for the app links. All programs are looked
  up before the first one starts. One call starts 64 programs at most, and a call that needs more starts none.
- **Commands that break the rules.** Such an app opens documents when `%f`, `%F`, `%u` or `%U` is an argument of its
  own, and its program has no field code. Else the file name could get into a script, or another argument could become
  the program. So the app is in no list, and the choice of it gives `NotForThisApp`.
- **D-Bus.** An app with `DBusActivatable=true` and no `Exec` gets the addresses with
  `org.freedesktop.Application.Open`, all in one call. When the session bus cannot start it, the error is
  `ProgramMissing`.
- **Documents.** A file is never executed, and the executable bit plays no role. A folder opens with the app for
  `inode/directory`. A device, a pipe and a socket give `NotOpenable`.
- **Types of programs.** The name of a file decides its type when the name is clear. For a binary program, such as
  `.exe` or `.msi`, the content must agree or be unknown. Else the content decides. So a picture that is named
  `setup.exe` goes to the picture viewer, and never to an app that executes programs. A text that is named `setup.scr`
  counts as a batch file when the MIME database knows its content, such as `@echo off`. For a script, such as `.bat`,
  `.sh` or `.js`, the name decides as long as the start of the file is a text. The MIME database only guesses the
  language of a text. A program that is named `photo.jpg` goes to the picture viewer too. The model of the folder shows
  the same type.
- **App links.** `open()` starts one with `AppLinks::launch()`, so it needs the approval. Without it, the error is
  `NotAllowed`, and the file goes to no app, also not to a chosen one. A file is an app link when its name, the name of
  its link target or its first group says so. The first group is `[Desktop Entry]` or `[KDE Desktop Entry]`. Such a
  group behind another line counts too when the MIME database takes the file for an app link. The smaller database that
  Qt has built in does not know this case, so the file is a text there. A text that is refused for this reason, such as
  a `help.txt`, cannot be opened from the desktop with an editor either. When no question can allow it, the error is
  `RefusedApp`. This is true for an app link that is named `notes.txt`, and for a damaged `.desktop` file. A file with
  only comments in its first 1 MiB counts as an app link too, because the library reads no more. An allowed app link
  goes to a chosen app also when it cannot start, so that an editor can repair it.
- **Location links.** The app for `x-scheme-handler/<scheme>` opens the address. A `file` address or a path opens as a
  document or a folder. When it leads to an app link or to another location link, the error is `RefusedApp`.
- **Addresses.** `openAddress()` opens an address that is in no file, such as a web page or `trash:///`, with the
  default app of its scheme. Without one, or when it takes only paths, the default app of `fallbackType` opens the
  address. The trash needs `inode/directory` there. The work is in the thread of the object, so the program does not wait
  for a portal. A path and a `file` address give `RefusedAddress`. The address is the `fileName` of a failure.
- **The folder itself.** `openFolder()` opens `folder` in the default app of `inode/directory`. It also opens the home
  folder, which the calls for entries refuse. The path is the `fileName` of a failure.
- **An entry in its folder.** `showInFolder()` asks the file manager to open the folder and to select the entry
  (`org.freedesktop.FileManager1.ShowItems`). `showOriginal()` does this for the file at the end of a symbolic link.
  When no file manager has this interface, when it gives an error, or when none answers in 10 s (`setShowTimeout()`),
  only the folder opens, as with `openFolder()`. A file manager that answers later can still show the entry, so the user
  can get two windows. Both starts get the same token. The wait holds no other call. A failure of the folder has its path as the `fileName`, and a failure of
  the entry has the name.
- **Always use this app.** `setDefaultApp()` changes only `$XDG_CONFIG_HOME/mimeapps.list`. It puts the app in front of
  the defaults of the type, and takes it out of the removed associations. Some programs ask for an association. So it
  adds one when the app has none with the type itself, also when it has one with a parent. Each other byte stays, and so
  do the group and the rights of the file. A symbolic link stays, and its target changes. When a
  `$desktop-mimeapps.list` of the user names another default, the call fails with `DefaultIsFixed`.
- **Damaged list.** A file with a NUL character, a key before the first group, or a line that is no comment, no group
  and no key with a value never changes. A key that a KDE program deleted (`image/png[$d]`) is valid. The new line for
  this type comes behind it. The error is `FileDamaged`, and the reason names the line.
- **Other programs.** The save takes the lock of the KDE programs (`mimeapps.list.lock`), and waits 2 s for it. Other
  programs take no lock. So the new file and the old one change places in one step, and the old one must be the one that
  was read. Else it comes back, and the change starts again with it.

These cases stay open:

- The app opens the path itself, a moment after the check. Another program can put another file there until then.
- An app can execute what it opens. For example, an installed Wine takes `.exe` files that are programs. The approval of
  the app links does not cover this.
- The content of some files does not show that they are no programs. A Java archive is a ZIP file, and an `.msi` file is
  an OLE file as old documents are. There the name decides. A drawing in the format SVG is a text, so it stays a script
  when it is named `setup.bat`.
- A path that is not UTF-8 goes only to an app that takes addresses. Another one gives `NotForThisApp`.
- An app that starts and then ends with an error gives no error here. An error in the answer of a D-Bus app goes only to
  the log.
- A disk with no exchange of two names, such as NFS, has only a second read directly before a plain rename. A write of
  another program between these two steps is lost, and nobody sees it. The library does this for `mimeapps.list` only.
  An error there would mean that such a home folder can never have a new default, and the loss is one choice of an app.
  The new file is complete and flushed before the rename.
- A write by a program that opened the old `mimeapps.list` before the save is lost on each disk.
- The new `mimeapps.list` has no access list and no extended attribute of the old one. When the old one has an access
  list, or the new one cannot have its group, the group gets no rights. A hard link to the old one is a file of its own
  after the save.
- The first use of the session bus in a process waits for the bus. When the bus hangs then, an app that has only a D-Bus
  name can hold the exit of the process, because Qt ends its connection there. So connect to the session bus at the
  start of the shell.
- An end of the process during the save can leave a file `.mimeapps.list.phosphor-` with a random end.
- When more than one program writes `mimeapps.list` during the save, the newest file can stay at such a hidden name. The
  call then fails, and the `reason` tells the name. The same holds when the hidden file cannot be read at that moment.
- A file that another program puts at the hidden name stays too. When it comes directly before the exchange, it becomes
  `mimeapps.list`, and the old list goes. When it comes directly before the removal of the hidden file, it is gone.
- One command can hold about 2 MB. A selection that needs more gives `StartFailed`.

## Properties

`FileProperties` tells what the rows of the model do not have, for a dialog with the properties of one or several
entries. It changes nothing.

```qml
FileProperties {
    id: properties
    folder: files.folder
    onFound: result => dialog.showFacts(result)
    onSized: (id, size) => dialog.showSize(size)
}

// At the start: properties.read([fileName, otherFileName], [fileId, otherFileId])
// When the dialog closes: properties.stop()
```

- **Three signals.** The dialog shows no row for the size until `sized()` comes. When there is no size,
  `unsized()` comes in its place. `found()` comes soon, with the name of the type and the rights. `sized()` comes when
  all files are counted, and for a large folder that takes long.
- **Only the newest read counts.** After `stop()`, a new `read()` or another `folder`, no signal of an older read comes.
  This is so also for a signal that waits in the event loop, and for a read whose disk hangs.
- **No wait.** Each read has a thread of its own. When four of them hang, the newest read waits until one ends.
- **All or nothing.** When a name has another file now, the error is `ChangedSince` and there are no facts. With several
  entries, the rights are the weakest ones, and `typeText` is empty when they have more than one type.
- **The size is the sum of the files,** and not the space that they use on the disk. A file with several hard links
  counts one time. There is no size at all when one part has none: a part that cannot be read, or one on another mount.
  A disk that is mounted only on demand stays as it is.
- **No link is followed.** A link in a folder counts as 0. A link that is an entry of the read itself has no type, no
  size and no rights (`isAccessKnown`), so several entries with a link have no size and no rights either.

## Design notes

- **One thread for each copy, for each move, for each `pack()` and `makeFromTemplate()`, and for each undo of the
  first three.** So a question or a slow disk stops only its own action. The thread does not wait at a question. It
  goes back to its event loop, and the answer starts it again.
- **One thread for each object.** `DesktopFolderModel`, `TemplateList`, `FileActions`, `TrashState`, `AppLinks`,
  `FileOpener` and `FileShare` have a thread of their own. `SameDiskFolders` starts one when it looks, and one more
  after each icon that hangs. The thread does each call into the folder, so a slow disk does not stop the interface.
  The destructor waits 500 ms for the thread. After that, a thread that hangs stays alone, and ends when its call
  returns. `std::exit()` ends the work of all threads, and waits 500 ms for all of them together. A thread whose owner
  still lives sleeps then until the program has ended, because the owner can be in a call into it.
- **Joined changes.** The first change opens a window of 100 ms, and later changes do not extend it. The window is 1 s
  for a write into an open file, such as a download. Thus a long copy shows its files while it runs.
- **Two watches.** `WatchedFileSet` of phosphor-fsloader follows the path of the folder and the store of the approvals.
  One inotify watch follows the content of the folder. `WatchedDirectorySet` does not fit, because it refuses to watch
  the desktop folder and each other standard folder of user files.
- **Files are opened once.** The next scan opens a file again only when its stamp changed. The name alone gives the
  MIME type when it is clear.
- **Fine row signals.** The model never resets. When more than 32 rows change their order, it gives `layoutChanged`.
  A slot can change the model during such a signal, and the rows follow after the present change.
- **Limit of the rows.** Each run of new or removed rows moves all rows behind it, in the thread of the interface.
  Thus a change of very many separate rows is slow. With 20000 files, half of them hidden and in alternation with the
  others, `showHidden` takes about 700 ms. With 5000 files it takes about 50 ms.
- **Limit of the scan.** The scan looks at each entry. When one entry is the mount of a dead server, the call hangs, and
  so does the scan. The model then stays in `Loading`, or keeps the rows of the last scan.
- **Own code for the trash.** `QFile::moveToTrash()` takes the name as text, so it cannot find a file whose name is not
  UTF-8. It renames with no `RENAME_NOREPLACE`, and for a file it removes the old name by its path at the end. So it can
  replace or delete a file that another program put there. It also knows no identity for an undo.
- **libarchive in the process.** A program such as `bsdtar` would give no error for one file, no progress and no way to
  see that a file changed. The library writes the bytes itself, so it knows each error of the disk.
- **One gate for the trash.** Each path of a trash goes through `src/trashgate.h`. While the variable
  `PHOSPHOR_SERVICE_FILES_TEST_ROOT` is set, a path outside of that folder ends the program. An empty value forbids each
  path. The tests set it, so that no test can reach the trash of a user.
- **For the tests of a program that uses this library.** Set `PHOSPHOR_SERVICE_FILES_TEST_ROOT=none` for all of them. A
  private `HOME` does not cover the trash on the other disks. In this repository, `ctest` in the top folder of the
  build sets it. `ctest` in a subfolder does not read that file. The tests of this library set the variable themselves.
- **The apps are read once.** Each call of `FileOpener` lists the application folders and looks at the stamp of each
  `.desktop` file. It opens only the files that changed. With 505 apps in a debug build, the first list took 30 ms and
  the next one 10 ms, in steps of 10 ms. A list for 5000 entries took 0.7 s in the thread.
- **Private name before the removal.** Empty renames an entry before it deletes it. So no undo can bring back a folder
  while its files go. The renamed entry must be the one of the list, and the info file at its old name too. This also
  finds an entry of our own that came back under the same name.
- **Limits of the watch.** The model does not see a change of a link target outside of the folder, or a mount over the
  folder. `refresh()` reads it. It also does not see a new right of an app of the system before the next scan.

## Dependencies

- [`phosphor-desktop-launch`](../phosphor-desktop-launch/README.md), compiled into this library: the reader of `Exec`
  and the start of an app.
- `PhosphorFsLoader` (private link), for `WatchedFileSet`.
- libarchive ≥ 3.6 (private link), for the archives of `pack()`.
- Qt6 ≥ 6.11 (Core, DBus, Qml).
- The MIME database of `shared-mime-info`, at run time and for the tests. Without it, Qt has only a smaller database of
  its own, or none. Then more files have no known type.
- Linux, for inotify, `/proc/self/fd`, `/proc/self/mountinfo`, `renameat2()`, `statx()` and `copy_file_range()`.
- [`phosphor-name-order`](../phosphor-name-order/README.md), an internal header: the order of the names.
