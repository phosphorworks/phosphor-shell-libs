<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# phosphor-service-files

This library gives a desktop shell the files of the user's desktop folder (`XDG_DESKTOP_DIR`) as a list model.

## Responsibility

The library reads the folder, follows the changes of other programs, and sorts the entries. It only reads. It writes,
moves and deletes nothing, and it has no UI.

- Find the desktop folder in `user-dirs.dirs`, and follow a change of that file.
- Show no entry when the desktop folder is the home folder, is missing or cannot be read, and tell why.
- Give plain data for each entry, with the name, icon and URL of a `.desktop` file.
- Give file names in a form that is safe to show, and check a new name.

Thumbnails, "Open with" and the places of the icons are not part of this library. The full data of an app (its
command and its actions) comes from `phosphor-shell-launcher`.

## Key types

| Type | Role |
| --- | --- |
| `DesktopFolderModel` | A `QAbstractListModel` of the folder, with the sort key, `foldersFirst`, `showHidden`, `state` and `reason`. |
| `FileEntry` | The data of one row, as a plain struct. `fileName` has the exact bytes of the name on the disk, and it is the key of the entry. |
| `EntryKind`, `FolderState`, `SortKey` | The enums. QML reads them from `Files`, such as `Files.Picture`. |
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

## Design notes

- **One thread for each model.** The thread does each call into the folder, so a slow disk does not stop the
  interface. The destructor waits 500 ms for the thread. After that, a thread that hangs stays alone, and ends when
  its call returns. `std::exit()` ends all threads in the same way, and waits 500 ms for all of them together.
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
- **Limits of the watch.** The model does not see a change of a link target outside of the folder, or a mount over the
  folder. `refresh()` reads it.

## Dependencies

- `PhosphorFsLoader` (private link), for `WatchedFileSet`.
- Qt6 ≥ 6.11 (Core, Qml).
- Linux, for inotify and `/proc/self/fd`.
