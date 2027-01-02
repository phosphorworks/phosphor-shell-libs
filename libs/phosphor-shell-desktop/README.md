<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# phosphor-shell-desktop

This library shows the icons of the desktop. It decides on which monitor and in which cell each icon stands, and it
saves these places.

## Responsibility

The `Phosphor.Desktop` module keeps the places of the icons, and it has the view with the selection, the keys and the
field of a rename. It reads no folder and changes no file. The app gives:

- a model of the files, in their sort order, with the role `fileName` or `name` and the roles of the view
- the monitors, each with its number of columns and rows
- the path of the file for the places

The app also does each action that the view asks for, for example to open or to rename a file.

## Key types

| Type | Role |
| --- | --- |
| `DesktopPlaces` | Holds the places, follows the source model, does the moves of the user, and writes the file. |
| `MonitorIconsModel` | The icons on one monitor, from `iconsOn()`. A row has the roles of the source, and `column`, `row` and `placeName`. |
| `IconSelection` | The selected icons and the current one. All monitors use one object. It follows a rename, a move, and a file that goes away. |
| `DesktopIcons` | The view of the icons on one monitor. |
| `DesktopIcon` | One icon with its name. |
| `DesktopMenu` | The menu of the empty desktop. |
| `IconMenu` | The menu of the selected icons. |
| `PopupMenu` | A list of entries as a menu at a position, in popup windows. |
| `NameConflictDialog` | The question when a name is taken. |
| `NoTrashDialog`, `EmptyTrashDialog` | A file that cannot go to the trash, and the question before the trash gets empty. |
| `FileTasks` | The copies and moves that run, and those that need the user after their end. Also the new folders, files and links, the renames, undos, opens and moves to the trash that failed, a trash that is not empty, a picture that did not become the wallpaper, and a choice about an app that was not saved. |
| `AllowLaunchDialog` | The question before an app link starts for the first time. |
| `OpenWithDialog` | The dialog that selects another app for a file, or for several files of one type. |
| `PropertiesDialog` | The properties of one icon or of several, with the switch that allows an app link to start. |
| `PictureSize` | Reads how many pixels a picture has, for the properties. |
| `LinkToAppDialog`, `LinkToLocationDialog` | The dialogs for a new link. |
| `IconKind` | What an icon stands for: `Folder`, `AppLink`, `LocationLink`, `Picture`, `File`, `Archive` or `Trash`. |
| `DesktopMonitor` | One monitor, as plain data: `identity`, `name`, `columns`, `rows` and `primary`. |

## Use

```qml
import Phosphor.Desktop

DesktopPlaces {
    id: places
    source: root.files             // a list model of the folder
    entriesComplete: root.isReady  // false while the folder is loaded or cannot be read
    stateFile: root.placesFile
    monitors: [{ identity: "ACME 27 1234", name: "DP-1", columns: view.columns, rows: view.rows, primary: true }]
        .filter(monitor => monitor.columns > 0 && monitor.rows > 0)
}

IconSelection {
    id: selection
    places: places
}

DesktopIcons {
    id: view
    places: places
    selection: selection
    monitor: "DP-1"
    topInset: root.barHeight
    onOpenRequested: names => root.open(names)
    onRenameRequested: (name, newName) => root.rename(name, newName)
    onRenameAllRequested: (names, fileIds, newName) => root.renameAll(names, fileIds, newName)
    cutNames: root.cutNames
    cutIds: root.cutIds
    onCutRequested: (names, fileIds) => root.cut(names, fileIds)
    onCopyRequested: names => root.copy(names)
    onPasteRequested: root.paste()
    acceptsFiles: true
    fileListOf: names => root.fileListOf(names)
    fileShare: root.fileShare
    sameDiskFolders: root.sameDiskFolders
    onDragListRead: (id, list) => root.readDragList(view, id, list)
    onFilesDropped: (paths, isMove, column, row) => root.takeFiles(paths, isMove, column, row)
    onFilesDroppedInto: (paths, isMove, folder, folderId) => root.takeFilesInto(paths, isMove, folder, folderId)
    onCopyHereRequested: (names, column, row) => root.copyTo(names, "DP-1", column, row)
    onCopyIntoRequested: (names, folder, folderId) => root.copyInto(names, folder, folderId)
    onMoveIntoRequested: (names, fileIds, folder, folderId) => root.moveInto(names, fileIds, folder, folderId)
    onTrashRequested: (names, fileIds) => root.trash(names, fileIds)
    onRemoveRequested: (names, fileIds) => root.trash(names, fileIds)
    onMenuRequested: (position, onIcons) => onIcons ? iconMenu.openFor(selection, position) : menu.open(position)

    DesktopMenu {
        id: menu
        anchors.fill: parent
        canPaste: root.clipboardHasFiles
        onPasteRequested: root.paste()
    }

    IconMenu {
        id: iconMenu
        anchors.fill: parent
        canPaste: root.clipboardHasFiles
        onRenameRequested: view.renameSelected()
        // Empty text for a source with no role `fileId`.
        function trashSelected() {
            root.trash(selection.names, selection.valuesOf(selection.names, "fileId").map(id => id ?? ""))
        }
        onTrashRequested: trashSelected()
        onRemoveRequested: trashSelected()
    }
}
```

`columns` and `rows` are 0 until the view has a size. The app leaves such a monitor out of `monitors`.

| Call | What it does |
| --- | --- |
| `move(names, monitor, column, row)` | The user moves icons. The first name goes to the cell, and the others keep their distance to it. |
| `sortOnce()`, `cleanUp()` | Puts all icons into the order of the source, or each one into its nearest whole cell. |
| `isSorted()` | Tells that `sortOnce()` would move no icon, for the check mark of a sort order in a menu. |
| `rename(from, to, fileId)` | A file has a new name and keeps its place. The call can come before or after the change of the source. With the id, the file is selected again only when the source shows it. |
| `inDesktopOrder(names, first)` | These names in the order of the desktop: the monitor `first`, the primary one, and then the others by name, each by its columns. |
| `expect(name, monitor, column, row)` | A file that is about to appear, or that appeared just now, goes to this cell. |

A name is `placeName` of a row, which has the exact bytes, or text.

## The view

The model of the files has these roles for the view:

| Role | Content |
| --- | --- |
| `label` | The text that the user sees, with no character that can deceive. |
| `name` | The name of the file as text, for the field of a rename. |
| `kind` | A value of `IconKind`. |
| `icon` | The icon of an app, as a name or a path. |
| `path` | The path of a picture, for its preview. |
| `modified` | The time of the last change of the content. A new time loads the preview again. The old picture stays until the new one is there. |
| `changed` | The time of the last change of the file, also of its rights or its name. A new time loads the preview again only when it did not load before. |
| `isSymlink`, `mayLaunch` | A link to a file or a folder, and an app that the user allowed. |
| `isSystemApp` | A link to an app of the system, which needs no approval. A source can leave this role out. |
| `fileId` | Which file it is, as text. It stays when the name changes. A source can leave this role out. The symbol then shows while a new content loads. |

- **The icons are one Tab stop.** The arrow keys, Home and End move the current icon by its place. Shift selects more,
  and Space selects or clears. Ctrl+A selects the icons of all monitors. Return opens, F2 renames, and Escape clears.
  The Menu key and Shift+F10 ask for the menu. The ring shows only after a key.
- **Ctrl+X, Ctrl+C and Ctrl+V** ask with `cutRequested()`, `copyRequested()` and `pasteRequested()`, one time for each
  key press. As in the menu, there is no cut and no copy of the trash or of a link to an app, also with other icons. The
  app must have no `Shortcut` for these keys, because a shortcut comes first. The view does not know if a paste is
  possible. The app checks the same conditions as for `canPaste` and `isHomeFolder`. Other keys for
  the clipboard, such as Shift+Insert, go to the app.
- **The cut files** have their look while the app gives them in `cutNames` and `cutIds`. The two lists have the same
  order. An icon needs both the name and the id, so another file with the name does not look cut. A renamed file does
  not look cut while the lists have its old name. In phosphor-service-files, `FileClipboard` has these lists.
- **A drag of the icons** changes their places, also to another monitor. The view does this itself with
  `places.move()`, except while the places are locked. Above an icon that takes no files, the nearest free cell counts.
  When another monitor has too few free cells, the icons with no cell there stay where they are. With
  `arrangeAutomatically`, an icon changes its place only when it goes to another monitor.
- **A drag onto a folder or the trash** needs `acceptsFiles`. Then a frame shows the target, and a text at the pointer
  tells what a release does. The view asks the app and starts no file action itself:

  | Target | Signal |
  | --- | --- |
  | A folder in `sameDiskFolders` | `moveIntoRequested()` |
  | Another folder | `copyIntoRequested()`, and with Shift `moveIntoRequested()` |
  | A folder, with Ctrl | `copyIntoRequested()` |
  | A free place, with Ctrl | `copyHereRequested()`. The app gives the place of a copy to `places.expect()`. |
  | The trash | `trashRequested()`, or `removeRequested()` for links to apps only, as in the menu |

  The app gives `sameDiskFolders`. `SameDiskFolders` of phosphor-service-files finds them with no wait for a disk. A
  folder that is missing in the list gets a copy without Shift, and nothing is deleted.

  The desktop refuses a drag that it cannot do for all its icons, with no text and no frame. The trash and the link of an
  app have no copy, and they do not go into a folder. Ctrl never moves a file, so it has no effect above the trash.
- **The drop does what the last text said, or nothing.** When a file or the target goes away during the drag, or another
  file has its name, the text goes. The next move of the pointer shows what is possible then. The app still compares the
  ids before it moves a file, because a file can change after the drop.
- **A drag to another program** needs `fileListOf`. The view calls this function one time at the start of a drag, with
  the names of the icons. It returns the bytes of a `text/uri-list` with their files. In phosphor-service-files,
  `writeClipboardFiles()` makes such a list with correct escapes, also for a name that is not UTF-8. Without the
  function, or with an empty list, other programs take nothing. They also take nothing when the trash or the link of an
  app is in the drag, because these have no copy.
- **A program in a sandbox** cannot open the files of the list, because they are outside of its sandbox. With
  `fileShare`, the drag also has the format `application/vnd.portal.files`. Browsers and programs built on them read it.
  GTK and Qt programs gain nothing: GTK takes the list when a drag has both, and Qt does not read this format. A browser
  gives its content, a key, to the desktop portal, and can read the files then. `fileShare` is a `FileShare` of
  phosphor-service-files with the same folder, or an object with its `prepare()`, `share()`, `waitForKey()`, `end()` and
  `keyReady()`. The view does each call itself, by the names of the methods. So another object must be a C++ one with
  the same types. With an object that has no such `prepare()`, the drag has no key, and a warning is in the log. The
  list stays the first of the two formats, so other programs get the same files as before.
- **The key is for the whole drag, or there is none.** All icons must be regular files that the user can read, and 200
  at most. A folder, a link, an app link, a location or the trash in the drag means no key for all of them. The same is
  true for a name that is not UTF-8, and for a file that changed to another one. The other program then has the list
  only, as it does without a portal. The drag can still offer the format, with an empty content. The user sees no
  message.
- **The files go to the portal when the pointer leaves the windows of this program.** A drag that stays on the desktop
  normally gives it nothing. The limits below tell the exceptions. The key is there when the portal has all files. Many
  programs ask at the moment when the drag enters their window, which is a little before that. The interface then waits
  for the key, one time for each drag and for 20 ms at most. When this is too short, the drag gives no key any more, and
  the other program has the list only.
- **The other program decides** if it copies or moves the files, and does this itself. The desktop deletes no file after
  a drag, whatever the other program answers. An icon goes when its file goes. Beside the pointer, only the stack shows
  there, and no text.
- **Files from another program** need `acceptsFiles`. The view reads the `text/uri-list` of the drag with
  `DragOfferReader` of phosphor-wayland, and gives its bytes to the app one time with `dragListRead(id, list)`. The app
  answers with `setDragList(id, paths, label, refusedFolders)`, or with `refuseDragList(id, reason)`, which writes the
  reason to the log. The paths are exact bytes, and `label` is the name of the only file, safe to show. In
  phosphor-service-files, `readClipboardFiles()` reads such a list and refuses it as a whole for one bad entry, and
  `displayText()` makes the label.
- **`refusedFolders`** has the name of each folder icon that is in the list, or that is in a folder of the list. Such an
  icon takes nothing, and it shows no text and no frame. The app only compares the bytes of the paths, because a look at
  the disk can take a long time. It does not see when a link or a mount hides that a folder goes into itself. A folder
  icon that comes after the answer, or that gets another name, is not refused either. So the file action must still
  refuse a folder that goes into itself.
- **Without an answer of the app, the desktop refuses the drag,** with no text. After the answer, the text comes with
  the next motion of the pointer. So a pointer that rests shows no text when a slow program gives its list. The drop
  gives `filesDropped(paths, isMove, column, row)`. The app copies or moves the files, and gives the place of the first
  one to `places.expect()`.
- **A drop onto a folder icon** gives `filesDroppedInto(paths, isMove, folder, folderId)` and not `filesDropped()`.
  `folder` is the name of the icon, and `folderId` is its role `fileId`. The app compares the id again before it changes
  a file. For a link to a folder, both values are those of the link. So the id does not tell if another folder came to
  the target of the link. A link that leads nowhere has the kind `File`, so it counts as the free desktop.
- **The desktop copies these files, and with Shift it moves them.** The same is true for a folder icon, also when it is
  in `sameDiskFolders`. The desktop still copies when the other program allows no move. It also copies when the list has
  no line end, because such a list can be cut in the middle of a path. The app removes the originals itself, after a
  complete copy. For the desktop folder, `moveHere()` of phosphor-service-files does that.
- **The view answers "copy" to the other program, also for a move,** so that this program deletes nothing. The
  compositor decides what the other program hears. So after each enter and each motion that the view accepts, it tells
  the compositor with `answerOnlyCopy()` of `DragOfferReader` that only a copy is possible.
- **A very short gap stays in that answer.** Qt sends its own answer first, and that one allows all actions of the other
  program. A release between the two with Shift can still give "move", on a compositor that looks at the keys first. The
  other program can then delete its files before the copy or the move of the app is complete. A compositor that follows
  the preferred action of the target has no such gap.
- **The desktop refuses files from another program** in these cases:
  - They are above the trash, or above a folder in `refusedFolders`.
  - The other program allows only a move.
  - `DragOfferReader` does not work there.
- **Limits of a drag:** it needs a mouse or a touchpad, and not a finger or a pen. While the text says "Move" for files
  of another program, the pointer can show the sign of a copy. The other program draws its own picture, and a wide one
  covers a part of the text. The list has the names from the start of the drag. So a file that gets a new name during
  the drag is missing for the other program.
- **Limits of the format for browsers:**
  - A program in a sandbox gets the names in the list also when it cannot open the files.
  - A program can ask for the key while the drag only crosses its window. It can then read the files until the user
    logs out, with no drop.
  - The desktop portal remembers the path and not the file. So a program with the key gets another file when that one
    took the path before the first use of the key. After that, such a program can still read each file that gets the
    path, until the user logs out.
  - The key ends when the other program reports the end of the drag. A program that gives the key to the portal only
    after that gets no files. The key also ends when the user presses Escape or clicks this program before the report.
  - On the way to another window of this program, such as another monitor, the files can go to the portal a moment too
    early. This can also happen when the user cancels the drag above this program. No other program gets the key then.
  - Under heavy load, a drop on a browser can be lost, and nobody knows if this format makes that worse.
- **A rename** starts with F2, `startRename()` or `renameSelected()`. The app gets `renameRequested()`, renames the
  file, and calls `places.rename()` and then `finishRename(name, newName, "")`, both with the names of the signal. When
  the source has the role `fileId`, `places.rename()` needs the id of the file too. With the text of an error, the field
  stays open and shows it. When `finishRename()` returns false, the field is not there any more, and the app shows the
  error itself.
- **A rename of several icons** has one field, at the first of them on this monitor. The app gets one
  `renameAllRequested()` with the names, the id of each file and the typed text. The order of the names is the one of
  the numbers. The app then calls `places.rename()` with the id for each file that has a new name, and one time
  `finishRename()` with the first name. It gives an error only when no file has a new name. When some files failed, the
  field ends without an error, and the app shows the failures itself. After an undo, the app calls `places.rename()` in
  the same way.
- **The view does not rename** the trash, or an app together with other icons. The app gets F2 then, and also when
  this monitor has none of the selected icons. It can call `renameSelected()` of another view.
- **When the field goes away on its own,** for example with its file, the icons take no keys until a pause of a double
  click. The user still types then, and Delete or Return is not for the icons. The app gets none of these key presses
  either. A held key counts as typing, also when its first repeat comes after the pause. Tab and Shift+Tab move the
  focus on. A click, a new focus of the icons, or the ring on the renamed icon after `places.rename()` ends this at
  once.
- **The field is for one file.** It ends when the file goes away, or when `fileId` tells that another file has the name.
  It also ends when the user selects other icons, for example on another monitor. While the app renames, it waits for
  the answer first. The app must not change the selection while the field is open: the field does not see when one call
  of `selection.select()` takes one icon out and puts another one in. An undo of another selected file ends the field.
- **The selection never takes another file.** When in doubt, it loses an icon. A renamed file stays selected when the
  app calls `places.rename()`, before or up to 5 s after the file goes. A file that went away does not come back by its
  old name. When both names had an icon at the same time, both leave the selection. A file with no icon for a while,
  for example with no monitor or while the folder loads, is selected again when it has one.
- **A rename with an id** is stricter. The new name is not in `selection.names` until the source shows it with this id.
  When the user selects something in this time, the renamed files do not come back into the selection. The user can
  select the renamed icon itself. It leaves the selection when the source then shows another file with this name. After
  that, the name counts again, so a file stays selected when a program saves it as a new file.
- **A late source** can show a file at a name that another file has by now, for example after two renames in a row. An
  action would reach the other file, so nobody can select this icon until the source follows, for 5 s at most.
  The arrow keys stop at this icon in that time. A source that is late for more than 5 s has no such protection. When a
  rename and its undo both come before the source follows, the name alone counts.
  After a rename of a file with hard links, its links on the desktop cannot be selected for 5 s, because they have the
  same id. A file that had no place for its icon, and gets one in this time, has no such protection.
- **An app that the user did not allow** comes with `openRequested()` as each other icon. The view knows nothing about the
  approval, so the app looks at `mayLaunch`, asks the user first, and starts nothing before the answer.
- **`problem`** shows a message in place of the icons, for a desktop folder that does not exist or cannot be read,
  and for a file in its place. `folderRequested()` asks the app to make the folder. Only the message for a folder that
  does not exist has the button for it.
- **A preview** loads in another thread and in a small size. The icon of the kind shows until then, or when
  a new content does not load. When only the name is new and the load fails, the old picture stays.

## The menu of the desktop

`DesktopMenu` shows the values that the app gives, and it changes none of them. A signal asks for each action and for
each change, for example `sortRequested(key)` or `lockPlacesRequested(on)`.

- **What is possible:** `canPaste`, `undo`, `templates`, and `hasDisplays` and `hasAppearance` for the pages of the
  settings program. Without the program, these two entries are absent. With no template, that group is absent. `undo`
  is the kind of the last action, as in a task of `FileTasks`, and the menu makes the text.
  `templates` has the names as the user sees them, with no character that can deceive, as `label` above.
- **`isHomeFolder`** is for a desktop folder that is the home folder. The entries for files are then dim, and so is
  "Desktop icons".
- **The windows.** The menu and its submenu are each an `xdg_popup` of the surface of the desktop. The compositor must
  show the popups of a background surface in front of the windows.
- **The menu closes** at a press outside, with Escape, when another window of the program or another program gets the
  keyboard, and with its monitor. The app calls `close()` when the session locks and when the overview opens. A press
  on a window that does not take the keyboard from the desktop does not come to this program, so the menu stays.
- **The keys** stay with the desktop, and Qt gives them to the open menu. After it closes, they go to the icons again.
- **`PopupMenu`** does the same for any list of entries of `ContextMenu`.

## The menu of the icons

`IconMenu.openFor(selection, position)` reads the roles `kind`, `label`, `isSymlink`, `mayLaunch` and `isSystemApp` of
the selected icons at that moment, and shows the menu for them. Each signal asks the app for one action on
`selection.names`.

- **What is possible:** `apps`, `appActions`, `canPaste`, `pinned`, `canPin` and `trashIsEmpty`. The app sets them for the
  present selection. With `canPin` false, a pinned app can still be unpinned.
- **The names** in `apps` and `appActions` come from other programs. They must be safe to show, as `label`.
- **An app that the user did not allow** has a dim "Open", and so do its actions. With one in the selection, "Open all"
  is dim too. "Allow launching" gives `launchingRequested(true)`. The app then shows the command and asks, because the
  menu does not show what starts. `mayLaunch` is only a hint, and the file can change while the menu is open. So the app
  starts `openRequested()` and `appActionRequested()` only through a function that checks the approval again.
- **An app of the system** (`isSystemApp`) has no entry "Allow launching", because it starts with no approval. Give no
  `mayLaunch` in the `facts` of its `PropertiesDialog`, and the switch is absent there too.
- **Several icons** have only the entries that apply to all of them. "Move to the trash" also takes the link of an app,
  and the app stays. For links to apps only, the entry is "Remove from desktop" (`removeRequested()`).
- **The keys that the menu shows**, for example Delete or Ctrl+C, are only a hint. The view does Return and F2, and
  it asks for a cut, a copy or a paste with its own signals. The app does the others.

## The dialogs

The app puts a dialog in the middle of the monitor on which the user started the action, with no shade. It then calls
`forceActiveFocus()`. A dialog changes no file. It shows the data that the app gives, and a signal has the answer.

- **Return and Escape never delete, replace or allow**, unless the button for it has the keyboard. In
  `NameConflictDialog`, Return keeps both files and Escape skips the file. In the questions about the trash and an app
  link, the two keys are "Cancel". In `OpenWithDialog`, Return opens the file with the current app.
- **A new question** waits for the time of a double click before it takes an answer that replaces, deletes or allows.
  Thus the second click of the question before does not do that. It can still skip a file or keep both. The keyboard
  goes back to the card.
- **The question that the user saw** counts. Each answer of `NameConflictDialog` has the number `question`,
  `emptyRequested()` has the `id` of the list, and `allowRequested()` has the `token` of `info`. The app gives them to
  the library, which refuses an answer to something else.
- **"Replace"** is there only when `canReplace` is true. Give the value of `FileConflict::canReplace` for each question.
  It is false when the old file has no trash, and then the dialog has only "Skip" and "Keep both". The question comes
  again with a new number when one of the two files changed before the answer.
- **The size of the trash** shows only when `isSizeKnown` is true in the `list` of `EmptyTrashDialog`. Do not give the
  size of only a part of the items.
- **`AllowLaunchDialog`** shows the whole command and that of each action as plain text, in the order in which the words
  run. It cuts only the names, which the file selects. They are in quotes, and what looks like a quote in a name shows
  as an apostrophe. When the card is higher than the monitor, only the rows scroll, also with the keys. With
  `storeUsable` set to false, it says that nothing started, and nothing can be allowed.
- **`PropertiesDialog`** shows a row only for a value that the app gives. Its switch never allows an app link itself.
  The app then shows `AllowLaunchDialog`, and the switch follows `mayLaunch`. Each text of `facts` must be safe to show,
  also `linkTarget`, `url` and the paths. A folder has a `size` only when the app counted all of it.
- **The size of a picture** comes from `PictureSize.read(path)`. It reads in a thread of its own, and then
  `sized(id, width, height)` comes. A photo that is turned has the size that the user sees. Most formats need only the
  header, and some need the whole file, such as HEIF. It reads at most 8 MiB. There is no signal when a format needs
  more, for a link, for a broken file, and for a drawing with no pixels such as an SVG or a PDF file. There can
  be none for a raw photo of a camera that is a TIFF file, because its first picture can be a small preview. No signal
  comes after `stop()` or a new `read()`. The app calls `stop()` when the dialog closes.
- **`LinkToLocationDialog`** waits after `addRequested()`, and **`LinkToAppDialog`** after `picked()`, so a second press
  makes no second link. The app closes the dialog when the link is there. After each failure, it calls `showProblem()`,
  or else the dialog waits with no limit. "Add" then works again for a second try, and the data of the user stay.
- **Why a link is not made.** For `LinkToLocationDialog`, `showProblem("name")` and `showProblem("address")` show the
  cause at the field. `LinkToAppDialog` has no such field. So for it, and for each other cause such as a full disk, the
  app calls `showProblem("")` and gives a task to `FileTasks`. The app writes no text itself.
- **The names** (`label`, `displayName`, and `name` of an app or an action) must be safe to show. A dialog does not
  check them. The icon of an app loads only as a name or a path, and never as an address.

## The copies and moves

`FileTasks` is a card for the place of the notifications. The app gives plain values in `tasks`, and the card makes each
sentence from them. The comment in `FileTasks.qml` lists the values.

- **A new archive** is a task with `archive`, the name that the app gave to `pack()`. The file can get a number. While
  it works, the card says for example "Pack Projects into Projects.zip" or "Pack 3 items into Archive.zip". A good end
  shows nothing. A failure has one `cause` for all of it, because there is no archive then: "The disk is full.
  Archive.zip is not made." Each value comes from the result of `FileActions::pack()` in phosphor-service-files. Give
  these at the end:

  | Value | From | The card says |
  | --- | --- | --- |
  | `cause` | The error of the failure, or that of the result when `failures` is empty. `"canceled"` for a stop by the user. Empty for a good end. | The sentence of the cause. For `"specialFile"`, it is "A pipe, a socket or a device cannot be packed." |
  | `cause` `"nameNotPackable"`, `refusedLabel` | `NameNotPackable` and `displayText()` of `refusedName` | "An archive cannot hold the name back\slash.txt." |
  | `newLabel` | `displayText()` of the `newName` of the failure | "Archive.zip can be on the desktop.", and not that it is not made. There is no "Try again" then, and no sentence for `hiddenRest`. |
  | `hiddenRest` | the first one of `hiddenNames` | After the other sentences, "A hidden part of it stays on the desktop." This is so after a stop by the user too. Without a `cause`, it says nothing. |
  | `targetFolder` | `targetFolder` of the failure, as for a copy | For example "The desktop folder was moved. Archive.zip is not made. A hidden part of Archive.zip stays in it." With `"moved"` and `"deleted"`, there is no "Try again". |

  "Try again" gives `retried()` with all of `fileNames`, because the archive needs each item.
- **A new link that failed** is a task with only `id`, `link` ("app", "location" or "file"), `label` and `cause`. For
  example, the card says "The disk is full. The link to Studio server is not made." A new link that works is no task.
  The user can type or paste any text as the name, so the app makes `label` safe to show, as each other name.
- **The second try of a link** is in its dialog, or in the menu of the icon for `"file"`. So the card has no "Try again"
  for it. When the user asks again, the app removes the old task, because its sentence is not true after a good try.
  After another failure, it adds a task with a new `id`. Thus a screen reader hears that too.
- **A new folder or file that failed** is a task with only `id`, `make`, `cause` and, for a template, `label`. `make` is
  `"folder"`, `"textFile"` or `"template"`. The card says for example "The disk is full. The new folder is not made."
  or "The disk is full. Letter.odt is not made." For a template, give the first one of `hiddenNames` as `hiddenRest`,
  and the card adds "A hidden part of it stays on the desktop." When the result has a `fileName`, the disk did not show
  if the file is there. Give its `displayText()` as `newLabel`, and the card says "Letter.odt can be on the desktop."
  There is no "Try again", because the menu does it.
- **A move to the trash that failed** is a task with only `id`, `isTrash`, `count`, `failed`, `label` and `cause`. The
  card says for example "You do not have permission. notes.txt is not moved to the trash." or "You do not have
  permission. 2 of 3 items are not moved to the trash." For the error `NoTrash` without `canBeInTrash`, the app shows
  `NoTrashDialog` and does not count the item in `failed`. Each other failure counts. Give `cause` from the first one
  that counts. Without one, the app adds no task. For a failure with `canBeInTrash`, give its name in `unsure` too. The
  card then says "notes.txt can be in the trash.", or for several items "2 of 3 items are not moved to the trash. Check
  notes.txt." When such a failure has the error `NoTrash`, its cause is `"other"`, because that disk can have a trash.
- **A rename of several items** is a task with only `id`, `isRename`, `count`, `done` and `cause`. It comes only when at
  least one item has no new name. The card then says for example "Another program changed the files. 2 of 3 items have a
  new name." It has no "Try again". When the rename field shows the error, the app adds no task.
- **A rename of one item** that failed when the field is gone is the same task with a `count` of 1 and its `label`. The
  card then has the title "Rename notes.txt" and only the sentence of the `cause`, as the field would show it. For a
  name that is taken, the cause is `"nameTaken"`.
- **An open that failed** is a task with only `id`, `open`, `count`, `failed`, `label`, `appName` and `cause`. `open` is
  `"app"` when the first item that failed is an app link, else `"file"`. The card says for example "notes.txt is not
  opened. Kate is not installed." or "Kate is not started. Its program is not installed." For several items it has one
  reason, that of the first one, and then "2 of 3 items are not opened." The sentence with the name stays before a
  reason with "It" or "Its". The card has no "Try again", because the user opens the item again on the desktop.
- **A terminal that did not open** is a task with only `id`, `open`, `appName`, `cause` and, for a folder icon, `label`.
  `open` is `"terminal"`, and `appName` is the program that did not start. `label` is the name of the folder icon. The
  card has the title "Open a terminal here", and says for example "No terminal is set up." or "The folder Projects is
  not available."
- **A web page that did not open** is a task with only `id`, `open` and `cause`. `open` is `"webPage"`. With the cause
  `"noApp"`, the card says "No web browser is installed.", else "An error occurred. The page is not opened." Its title is
  "Open a web page".
- **A picture that did not become the wallpaper** is a task with only `id`, `isWallpaper`, `label` and `cause`. `cause`
  is `"notShown"` for a picture that the wallpaper cannot show, `"missing"`, or the reason why the setting is not
  saved: `"diskFull"`, `"readOnlyDisk"`, `"noPermission"` or `"other"`. The card says for example "notes.png cannot be
  shown as a wallpaper. The wallpaper is not changed." It has no "Try again".
- **A choice about an app that was not saved** is a task with only `id`, `setting`, `label` and `cause`. With
  `"defaultApp"`, the card says for example "You do not have permission. Kate is not the default app for this type."
  With `"launching"`, after the user turned the switch off, it says "You do not have permission. Kate can still start."
  `label` is the name of the app, and the causes are those of the wallpaper setting. It has no "Try again".
- **A link to open that leads to no file** is still on the desktop, so its cause is `"targetMissing"` and not
  `"missing"`. In phosphor-service-files, both have the error `FileMissing`. Look if the entry is in the folder.
- **A type that no app opens** is no failure for the card. The app asks which app to use, and does not count this item
  in `failed`. For several files of one type, `OpenWithDialog` has their `count` and shows it in the title. Files of
  several types have one dialog for each type, one after the other. The other values come from the first item with another error. Without one, the app adds no task.
- **An undo that failed** is a task with only `id`, `undo`, `label`, `cause`, `inTrash` and `failures`, or with `count`
  and `done` for several items. For a copy, `failures` has the items whose replaced file did not come back. The card
  says for example "Another program changed the files. The rename of notes.txt is not undone." or "Another program
  changed the files. 1 of 3 items is changed back." It has no "Try again", because the step of the undo is gone. An old
  name that is taken now has the cause `"changed"`. The cause `"missing"` has the same sentence. When it is the new
  file, copy, folder, link or archive that is gone, no other sentence follows.
- **Each undo that failed** needs a new `id`. Thus a screen reader hears each of them.
- **An undo that did all of it** shows no card, also with a `cause`.
- **An undo that brought an item back with a loss** is not a good end. Give the names of such items as `partial`. The
  card then says "The trash was emptied in part. Projects has only a part of its files." It also shows when `done` is
  equal to `count`, and after a stop by the user. It names three items, and counts the others.
- **Where the values of such an undo come from.** In phosphor-service-files, such an item has the error `PartlyRemoved`.
  It is in `fileNames` and also in `failures`. Give `done` as the length of `fileNames`. Give `count` as `done` and the
  number of failures with another error. Give `cause` from the first failure with another error, and leave it empty when
  there is none.
- **An undo of a move after which not all is as it was.** Give `failures`, and `place` for the folder that the move had
  put the items in. The card then says for example "Projects is back on the desktop. The one in Work was not deleted."
  or "Projects is back in Work, with the name Projects 2." It names three items, and counts the others. When an item has
  nothing to tell, the card does not name it. Give `count` from `FileActionResult::count`. Give `done` as the length of
  `fileNames` and the number of failures with a `newName` whose `fileName` is not in `fileNames`. After a "Replace", an
  item can be in both, because only the old file did not come back. Give `cause` from the first failure that `done` does
  not count, and leave it empty when there is none. Each value of `failures` comes from `FileActionFailure`:

  | Value | From |
  | --- | --- |
  | `isBack` | `newName` is not empty |
  | `label` | `oldName` |
  | `newLabel` | `newName`, when it is not empty and not `oldName` |
  | `oldPlace`, `oldFolder` | `oldFolder`: the name to show, and the path |
  | `original` | `outcome`: `"whole"` for `BothStay`, `"part"` for `OriginalPartial`, `"gone"` for `OriginalGone`. Else empty. |
  | `originalHasMore` | `OriginalPartial` with `isNewComplete == false`, when `isBack` is true |
  | `isIncomplete` | `OriginalGone` with `isNewComplete == false`, when `newName` is not empty or with `hasHiddenCopy` |
  | `originalCanBeThere` | `canOriginalBeThere` |
  | `hasHiddenCopy`, `isOriginalHidden` | the values with the same names |
  | `hiddenRest` | the first one of `hiddenNames`, when `newName` is empty and both of the values above are false |
  | `hasWriteError`, `targetFolder` | as for a move |

  An item that is not back shows only when a copy or a part of it has a hidden name, or when the other one is gone,
  lost files or has a hidden name. For example, "The move of Projects is not undone. The one in Work has only a part of
  its files." When `failures` is empty and the undo has an error, give `cause` from the error of the result.
- **An undo and the trash.** `inTrash` tells what the app knows. Give `"seen"` only when the item was seen in the trash
  after the failure. The card then says "notes.txt is still in the trash." Give `"maybe"` only when an undo of a copy, a
  new file or a new archive began to move it to the trash, and nobody can see where it is. For an archive,
  `canBeInTrash` of the failure tells that. The card then says "The copy of notes.txt can be in the trash." Without a
  value, the card says only that the action is not undone. For several items, the card tells only the count.
- **An undo of a "Replace" that changed nothing.** The replaced file was not in the trash any more, nobody could see it
  there, or the library cannot use that trash. The card then says "The copy of Projects is not undone. The old Projects
  is not in the trash any more." or "The move of Projects is not undone. The old Projects can be in the trash." Give the
  cause `"oldMissing"` when the error of the first failure that `done` does not count is `NotInTrash` and its
  `replacedState` is `CanBeInTrash` or `NotInTrash`. This cause has no sentence, because `oldInTrash` tells it. Give the
  cause `"noTrash"` when the `replacedState` of that failure is `InTrash`, because the file is there and its trash
  cannot be used. The card then says "The trash of this disk cannot be used. The move of Projects is not undone. The old
  Projects is in the trash." An undo that brought the new file back and then found no old one counts as `done`, so the
  card says only the last sentence.
- **A trash that is not empty** after "Empty the trash" is a task with only `id`, `isEmptyTrash`, `count` and
  `failures`. The card says for example "You do not have permission. notes.txt is still in the trash." It says "is" only
  when each item was seen in the trash after the failure, and else "can still be". When all of several items stay, it
  says "The trash is not emptied." When nobody saw any of several items, such as in a trash that cannot be read any
  more, and `isUnsure` is false for each one, it says "Some items can still be in the trash." with no number. An item
  that nobody knows to be deleted by the user stays at each try, so the card asks the user to check it in the trash. It
  names three such items, and counts the others. It has no "Try again", because a new try needs a new list and a new
  question. Give `count` as that of the list, and one failure for each of `FileActionResult::failures`. `isInTrash` and
  `isUnsure` are the values of `FileActionFailure` with the same names. Give the cause `"usedByUndo"` for the error
  `UsedByUndo`. It has no sentence, so the card says only "notes.txt is still in the trash." Give no task when the error
  of the result is `Canceled`, because `failures` then does not have the items that had no turn. With `UnknownList`,
  nothing is deleted. Make a new list, and ask again.
- **A task that ended** shows only when it has something to tell. A good end shows nothing, and so does a stop by the
  user. But an entry with `original` had a complete copy before the stop, so the card tells what is left of its
  original.
- **"Try again"** is there only for an error that can go away, such as a full disk. When the target folder was moved or
  deleted, it is not there. It stays for one that is not found, because its disk can come back. `retried()` has the
  names of only the entries with such an error. An entry that has its new name, or whose original is gone, is never one
  of them.
- **An original that is still there** after a move to another disk has a sentence of its own. It tells whether the
  original is whole. When the copy is not sure, the card says to check it, and it does not say that the copy is there.
  When the target folder is not available, nobody can check it, so the card says only that the copy was in it. A copy
  can also fail after it is complete, and stay because its original changed or cannot be read. It gets the sentence of a
  whole original.
- **An original that is gone** after a complete copy has a sentence too, because the new one is the only one now. The
  card has no "Try again" for it. With several entries, the card names three originals that are gone and three that are
  still there, and it counts the others of each kind. The first of those that are gone have a copy that can be
  incomplete, and then come those with only a hidden name. When not all of them have a sentence, the card also counts
  the others of these two kinds. One that is of both kinds counts as one that can be incomplete. An original that can
  still be there is one of the three too, but the rest of this kind has a number of its own. The first of those that
  are still there have a copy that is not sure.
- **An original that can still be there** after a move or a copy is one that the disk did not show. The card does not
  say that it is gone, for example "Projects is in Work. The original can still be there." When the disk also did not
  show a complete new one, the card says "Projects can be in Work. The original can still be there. Check both." The
  count of the items that are in the folder does not have such a new one. The card has no "Try again" for the entry,
  because it can be in both places. When the target folder is not available, the card does not ask to check it.
- **A target folder that was moved** during the work took the new entries with it. The card says that one time, and
  then "in it". For a folder that was deleted or is not found, the card says that it is not available, and what was in
  it. A cause that only tells the same about the folder is left out, and so is one that is not known. Another cause
  comes first, for example "The disk is full. The folder Work was moved. 3 of 9 items are in it."
- **Several items and such a folder.** The sentences about a part of an original name the item, for example "The
  complete Photos is in it." and "The copy of Photos was in it." With one item, they say "The complete one" and "The
  copy". The warning to check a copy is the same for one item and for several.
- **The order with such a folder.** Each sentence with "in it" comes after the one about the folder. The warning to
  check a copy comes after the others. Only the number of more originals can follow it, when each one before it has a
  warning, and the sentences about an error of the disk.
- **Which values lead to which sentence.** The app gives what is on the disk, and not what it wanted to do:

  | On the disk | `original` | `hiddenRest` | The card says |
  | --- | --- | --- | --- |
  | The new one with its name, and the whole original | `"whole"` | | "Projects is on the desktop. The original was not deleted." |
  | The new one with its name, and no original | `"gone"` | | "Projects is on the desktop. The original does not exist any more." |
  | A complete copy with only a hidden name, and no original | `"gone"` | the name | "The original Projects does not exist any more. A complete copy with a hidden name is on the desktop." |
  | A hidden copy, and the original | | the name | The cause, "Projects is not copied. A hidden part of it stays on the desktop." |
  | A part of the original, and all of it in the new one | `"part"` | | "The original Projects has only a part of its files. The complete one is on the desktop." |
  | The same, and the new one has another name | `"part"` | | "The original Projects has only a part of its files. The complete one is Projects 2 on the desktop." |

  Other values come from `FileActionFailure` of phosphor-service-files:

  | Value | From | What it does |
  | --- | --- | --- |
  | `newLabel` | `newName`, when it is not empty and not the name of the original | The card names the new one, for example "Check Projects 2 before you delete the original." Each entry of a task has its own. |
  | `targetFolder` | `targetFolder`: empty for `AtItsPlace`, `"moved"`, `"deleted"` or `"notFound"` | With `"moved"`, the card says for example "The folder Work was moved. 3 of 9 items are in it." With the others, it says "The folder Work is not available. 3 of 9 items were in it." Another value counts as empty. |

  Three values tell that the new one or the loss of the original is not sure. The user must know that before the
  original is forgotten:

  | Value | From | What it does |
  | --- | --- | --- |
  | `isIncomplete` | `OriginalGone` with `isNewComplete == false`, when `newName` is not empty or with `hasHiddenCopy` | The card says "Projects is on the desktop, but it can be incomplete. The original does not exist any more." |
  | `originalCanBeThere` | `canOriginalBeThere` | With `"gone"`, the card says "Projects is on the desktop. The original can still be there." With `isIncomplete` too, it says "Projects can be on the desktop. The original can still be there. Check both." |
  | `isOriginalHidden` | the value with the same name | With `originalCanBeThere`, the card also says "A part of the original has a hidden name now." |
  | `hasWriteError` | `writeError`, when it is not `NoError` | After the other sentences, the card says "The disk reported an error. Check Projects." It names three items and counts the others. It says nothing when the folder is not available, or when the only copy has a hidden name. |

  After a "Replace" that failed, one value tells where the old file is:

  | Value | From | What it does |
  | --- | --- | --- |
  | `oldInTrash` | `replacedState`: `"seen"` for `InTrash`, `"maybe"` for `CanBeInTrash`, `"gone"` for `NotInTrash`. Else empty. | After the other sentences, the card says "The old Projects is in the trash.", "The old Projects can be in the trash." or "The old Projects is not in the trash any more." It names three items and then says to check the others. This is so after a stop by the user too, and after the undo of a copy or a move. |

  Three errors of a "Replace" have a cause of their own. "Try again" is there only for the last one:

  | Cause | From | The card says first |
  | --- | --- | --- |
  | `"trashInReplaced"` | `TrashInReplaced` | "This would replace the trash." |
  | `"needsReplaced"` | `NeedsReplaced` | "Another item of this task needs the old Projects." |
  | `"noTrash"` | `NoTrash` | "The trash of this disk cannot be used." |

  With `OriginalGone`, `newName` and `hasHiddenCopy` tell if there is a new one, and not the error. Without both, give
  no `original`, and the cause `"missing"`, also after a stop by the user. With the cause `"canceled"`, the card
  would say nothing about the loss. When `canOriginalBeThere` is true then, give the cause `"other"`, because
  `"missing"` says that the original does not exist.

  With `"gone"`, give `hiddenRest` only with `hasHiddenCopy`. With no `original`, give it only without
  `isOriginalHidden`, because that name is in the folder of the original. When the new one has another name than the
  original, for example "Projects 2", `newLabel` has it. Else the user can take another "Projects" for the copy. `done`
  counts the entries that have a name in the target folder at the end, and those with `originalHasMore`. It also counts
  each one that can have a name there. So give the length of `fileNames` and the number of failures whose `newName` is
  not empty and not in `fileNames`. The card takes those that are not sure from this number.
- **The rows** stay the same items while the numbers change, so the card can get new values many times in a second.
- **The buttons** wait for the time of a double click after a row comes, goes, moves, ends or starts again. Thus the
  second click does not stop another task, and does not close a message that the user did not read.

## Where an icon stands

- **A saved place** counts when its monitor is there and its cell is inside the grid. The identity finds the monitor. The
  connector name decides when the identity is empty, or when two known monitors have the same one.
  When such a pair is known and one of them comes on a third connector, it gets the icons of the first one.
- **A monitor that goes away** gives its icons to the primary monitor, at the nearest free cells. A smaller grid does the
  same with the icons that are outside. The saved places stay, and count again later.
- **A new file** gets the first free cell of the primary monitor, column by column from the top left. While no monitor is
  marked `primary`, or while the primary one has no cells, a new file gets a cell elsewhere that is not saved.
- **A move of the user** saves the new place, also for an icon of a monitor that is away. A taken cell moves the whole
  group to the nearest free cells. When its shape fits nowhere, each icon takes the free cell that is nearest to it.
  Icons from another monitor than the first one follow as a group of their own.
- **More icons than cells:** the rest goes to the primary monitor and then to the other monitors, by connector name. When
  all are full, the last icons have no place. `restCount` and `rest` tell which ones. They get a cell as soon as one is
  free, and no file is lost.
- **A cell that is taken** when its file comes back stays with the other icon. The file gets the nearest free cell for
  now, and keeps its saved place. When two icons have the same saved place, the first one in the order of the source gets
  it at the next start.
- **Only the user changes a saved place**, for example with a move, a sort or a clean up. A move can also drop the place
  of another file: one that is gone, when an icon goes to its cell. It is like a new file when it comes back. No place
  drops while the folder is empty or not complete, or while a rename or `expect()` waits for the file. A row with the
  kind `IconKind.Trash` is no file of the folder, so a folder with only this row counts as empty.

A file that comes or goes never moves the other icons. Only `arrangeAutomatically` does that.

## The file

The file is JSON with a version. The names are in percent encoding, so each byte comes back. Places are in units of
cells, with a fraction for an icon between cells.

- A thread writes the file, only when the content differs: at once after a move of the user, and 500 ms after a file came
  or went. The end of the event loop writes the rest and waits up to 500 ms.
- A crash, a kill or `std::exit()` with no `quit()` can lose the last change. The app must let SIGTERM, SIGINT and SIGHUP
  lead to `quit()`. Where no event loop runs any more, it calls `save()` and then `waitForSaved()`, which starts no write.
- One object uses a file, and `stateFile` is set once.
- A file from a newer or unknown version, a file that cannot be read, and a file larger than 32 MiB stay as they are. The
  places then last until the program ends. `problem` has the reason.
- A cut file, or one with other content, gets the name `<name>.broken` before the first write, in place of an older one.
  `problem` tells it. When that fails, nothing is written.
- Of a file with mistakes in some places, each valid place counts. A copy with the name `<name>.broken` keeps the rest.
- A place does not expire by time. At most 20000 places are kept: first those of the files that are there, then those of
  the files that went away last. The rest is lost, also when a disk with these files comes back.
- A folder that is empty, or not complete, drops no place in memory. Only the size of the file is a limit then.

## Design notes

- **One cell for each icon.** An icon between cells takes the cell that is nearest to it. Thus "align to the grid" never
  finds two icons for one cell. A new file goes where no icon covers a part of the cell, as long as there is such a cell.
- **Automatic arrangement is a view.** The places without it stay in memory and in the file.
- **Joined changes.** The models follow the source in the next pass of the event loop, so a rename is one step.
- **No link to the folder library.** The numbers of `IconKind` are the numbers of `EntryKind` in
  `phosphor-service-files`. Only a test links both libraries.
- **A name is the identity.** A file that another program replaces between two updates, under the same name, counts as
  the same file. The same is true for a new file that has the old name and the row of a renamed one, for up to 5 s. The
  app calls `rename()` soon, in the order of the renames, and before the file changes again. When a rename uses the old
  name of another one while the source still shows it, the selection can lose the file.
- **A rename keeps its row.** The view of the icon then stays, with its field and its focus.
- **A source with text names.** With such a source, two names that are not valid UTF-8 can look the same. Both get a
  cell, but the place of the second one is not saved. When the first one goes away, the second one gets its name and
  its selection.

## Dependencies

- Qt6 ≥ 6.11 (Core, Gui, Qml, Quick).
- `Phosphor.Design` for the controls, the colors and the sizes.
- `phosphor-shell` for `PopupWindow`. `ShellEngine` registers this type.
- `phosphor-shell-widgets` for the icon of an app.
