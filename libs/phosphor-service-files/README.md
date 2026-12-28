<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# phosphor-service-files

This library gives a desktop shell the files of the user's desktop folder (`XDG_DESKTOP_DIR`) as a list model, and
does the file actions of the user in it.

## Responsibility

The library reads the folder, follows the changes of other programs, and sorts the entries. It changes a file only when
the program calls an action. It has no UI and no text for the user.

- Find the desktop folder in `user-dirs.dirs`, and follow a change of that file.
- Show no entry when the desktop folder is the home folder, is missing or cannot be read, and tell why.
- Give plain data for each entry, with the name, icon and URL of a `.desktop` file.
- Give file names in a form that is safe to show, and check a new name.
- Make a folder, an empty text file or a link, rename an entry, move entries to the trash, and undo these actions.
- Count the entries of the trash, and empty it.

Thumbnails, "Open with" and the places of the icons are not part of this library. The full data of an app (its
command and its actions) comes from `phosphor-shell-launcher`.

## Key types

| Type | Role |
| --- | --- |
| `DesktopFolderModel` | A `QAbstractListModel` of the folder, with the sort key, `foldersFirst`, `showHidden`, `state` and `reason`. |
| `FileActions` | The actions on the files of one folder, with `finished()` for each call, `canUndo` and `undoAction`. |
| `FileActionResult` | The end of one action, as a plain struct: the `id` of the call, the exact `fileName`, the `error` and an English `reason`. An action on several entries gives `fileNames` and `failures`. |
| `FileActionFailure` | One entry that such an action left alone: the exact `fileName`, the `error` and the `reason`. |
| `TrashState` | The `count` of the entries in the trash, and `isEmpty`, for the icon of the trash. |
| `FileEntry` | The data of one row, as a plain struct. `fileName` has the exact bytes of the name on the disk, and it is the key of the entry. |
| `EntryKind`, `FolderState`, `SortKey`, `FileAction`, `FileActionError`, `FileNameError` | The enums. QML reads them from `Files`, such as `Files.Picture`. |
| `displayText()` | Text of another program with U+FFFD for each control character, line break and direction character, and for most characters that show nothing. The joiners (U+200C, U+200D), the variation selectors and the tag characters stay. |
| `checkFileName()` | Checks a name for a new file, and gives a `FileNameError` when it is not valid. |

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
// actions.rename(fileName, field.text), with the role `fileName` of the row
// actions.moveToTrash([fileName, otherFileName])
// actions.listTrash(), then ask with `count`, then actions.emptyTrash(id of the list)
```

In QML, `fileName` is an `ArrayBuffer` with the exact bytes. `DesktopFolderModel.rowOf()` takes it. The row of a new
entry comes a moment after `finished()`.

## States

Only `Ready` has rows. `reason` gives an English text for a log or for IPC.

| State | When |
| --- | --- |
| `Loading` | The first scan of the folder has not ended. |
| `Ready` | The rows show the folder. |
| `HomeFolder` | The desktop folder is the home folder, also through a link. `XDG_DESKTOP_DIR="$HOME/"` gives this state. |
| `Missing` | There is no folder at the path. The model fills when the folder appears. |
| `NotAFolder` | There is a file at the path. |
| `Unreadable` | The user has no right to read the folder, or the disk gives an error. |

## Entries

- A link has the kind, the size and the time of its target. `isDangling` is true when the target cannot be reached.
- `mayLaunch` is true for a `.desktop` file with `Type=Application` when the executable bit of its owner is set. Only
  then is its `Name` the label. A location link always shows its `Name`.
- A `.desktop` file that is larger than 1 MiB is a plain file. So is one that has no valid group `Desktop Entry`.
- All text of an entry comes from other programs. Only `label` is safe to show. Check `url` before you open it.
- `mayLaunch` is the right at the time of the scan. The program that launches the app opens the file, and checks the
  right and the content again on that descriptor. The file can change between the scan and the start.
- A name that is not valid UTF-8 has its row too. `nameIsUtf8` is false, `label` has U+FFFD for each bad byte, and
  `path` is empty. An action on such a file needs `fileName`.

## Actions

- **Names.** A new entry with a name that is taken gets the next free number, before the extension: "New text file
  2.txt". A base name that is too long gets shorter, and no character is divided. `rename()` never uses a number.
- **No replacement.** The call that makes a name also tells that the name is taken. A file that another program makes at
  the same moment stays.
- **Disks with no safe rename.** Some disks do not know `RENAME_NOREPLACE`, such as NFS and some FUSE disks. There,
  `rename()`, a change of case and the undo of a folder, a link or a rename give `NotSupported`. `moveToTrash()` and
  the undo of a text file give `NoTrash`. They change nothing. New folders, text files and links work.
- **Characters.** Some disks refuse a character, such as ":" on FAT. A new folder or text file then gives `InvalidName`
  with `RefusedByDisk`. For `rename()`, the disk gives the same answer as one with no safe rename, so the error is
  `NotSupported`.
- **Case.** A change of only the case of a name works on a disk that ignores case. The entry has a temporary name for a
  moment.
- **Links.** A new link has the absolute path of the entry. An action on a link changes the link and not its target.
- **Undo.** `undo()` takes back the last 50 actions, in memory only. It works in the folder of the action. There is no
  redo. An undo that fails takes its step away, so the next `undo()` takes the action before it.
- **What undo refuses.** Undo acts only on the entry that the action made, renamed or moved: the same device, inode and
  time of birth. A new folder must be empty. A new text file must be empty with no write since then. A new right or an
  extended attribute does not count as a change.
- **Undo of a text file.** The file goes to the trash and is not deleted. Another program can have it open, or can be
  about to open it. The text that it writes is then in the trash. Without a trash, the undo gives `NoTrash` and the
  file stays.
- **Queue.** The actions run one after the other in a thread of their own. Only `emptyTrash()` has a second thread. The
  destructor and `std::exit()` wait 500 ms at most for the action that runs. The actions behind it do not start.

An action works with the name of an entry, and other programs can change the folder at the same time. These cases stay
open:

- `rename()` acts on the entry that has the name at that moment. It can be another one than the user saw.
- During an undo or a change of case, the entry has a hidden name (`.phosphor-` and a number) for a moment. An end of
  the process at that moment, or a disk that hangs or fails, leaves it there.
- When another program takes the name of an entry at that moment, the entry gets a number, or an undone rename keeps the
  old name. `fileName` of the failed result tells its name.
- On a disk with no time of birth, a new entry that got the inode of a removed one can look the same. Undo can then
  remove an empty folder or an equal link of another program, or move its file to the trash or to the old name. No
  content is lost.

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
- **Order.** The info file comes first and reserves the name. Then the entry moves with `RENAME_NOREPLACE`. After an
  error, the info file goes away again.
- **Read-only folders.** The kernel does not move a folder without the write right into another folder. It gives
  `NoPermission`, and the action does not change its rights.
- **Undo.** Each entry gets its old name back, and then its info file goes. When the name is taken, the entry stays in
  the trash (`Exists`). When it is not in the trash any more, the undo gives `NotInTrash`.
- **Empty in two steps.** `listTrash()` reads the trash of the home and that of the user on each other disk that is
  mounted now. Its result has the `count` for the question to the user. `emptyTrash(id)` deletes only the entries of
  that list. What came later stays. It has no undo, and it does not ask.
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
- **A trash that moves away.** Before each entry, empty opens the trash again from its path. When another folder is
  there, it stops in that trash with `ChangedSince`.
- **Full disk.** The private name takes space on some disks. When there is none, a file goes directly, and then the
  folders try again. A folder goes directly only when nothing else gives space. An undo of this process does not take an
  entry that goes directly.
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
- An end of the process between the info file and the move leaves an info file with no entry. It counts as nothing.
- An end of the process during the undo can leave an info file with no entry too.
- While empty works on an entry, the entry has a hidden name (`.phosphor-` and a number). An end of the process at that
  moment leaves it in the trash with that name and with its info file. A folder can then have only a part of its files,
  and nothing tells that later. On a full disk, this can happen at the old name.
- When the program or the object ends while empty works on a folder, no result comes. When another entry has the name
  of the folder by then, the hidden name stays, and at most a warning in the log tells it. The next `listTrash()`
  counts such an entry as a normal one.
- An end of the process while an entry gets its hidden name can leave a second info file, with the hidden name. It has
  no entry, and nothing removes it.
- When empty cannot remove an entry, the entry gets its name back. When that name is taken, or the disk has no safe
  rename or no space, the entry keeps the hidden name. The `reason` of its failure tells it.
  When the entry came just then, its info file can be a copy of the one of the entry before.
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

## Design notes

- **One thread for each object.** `DesktopFolderModel`, `FileActions` and `TrashState` have a thread of their own. The
  thread does each call into the folder, so a slow disk does not stop the interface. The destructor waits 500 ms for the
  thread. After that, a thread that hangs stays alone, and ends when its call returns. `std::exit()` ends all threads in
  the same way, and waits 500 ms for all of them together.
- **Joined changes.** The first change opens a window of 100 ms, and later changes do not extend it. The window is 1 s
  for a write into an open file, such as a download. Thus a long copy shows its files while it runs.
- **Two watches.** `WatchedFileSet` of phosphor-fsloader follows the path of the folder. One inotify watch follows its
  content. `WatchedDirectorySet` does not fit, because it refuses to watch the desktop folder and each other standard
  folder of user files.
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
- **One gate for the trash.** Each path of a trash goes through `src/trashgate.h`. While the variable
  `PHOSPHOR_SERVICE_FILES_TEST_ROOT` is set, a path outside of that folder ends the program. An empty value forbids each
  path. The tests set it, so that no test can reach the trash of a user.
- **For the tests of a program that uses this library.** Set `PHOSPHOR_SERVICE_FILES_TEST_ROOT=none` for all of them. A
  private `HOME` does not cover the trash on the other disks. In this repository, `ctest` in the top folder of the
  build sets it. `ctest` in a subfolder does not read that file. The tests of this library set the variable themselves.
- **Private name before the removal.** Empty renames an entry before it deletes it. So no undo can bring back a folder
  while its files go. The renamed entry must be the one of the list, and the info file at its old name too. This also
  finds an entry of our own that came back under the same name.
- **Limits of the watch.** The model does not see a change of a link target outside of the folder, or a mount over the
  folder. `refresh()` reads it.

## Dependencies

- `PhosphorFsLoader` (private link), for `WatchedFileSet`.
- Qt6 ≥ 6.11 (Core, Qml).
- Linux, for inotify, `/proc/self/fd`, `/proc/self/mountinfo`, `renameat2()` and `statx()`.
