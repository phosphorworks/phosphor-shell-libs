<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# Changelog

This file records each release of phosphor-shell-libs, the desktop shell service and surface libraries.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). The versions follow
[Semantic Versioning](https://semver.org/spec/v2.0.0.html), as the phosphor-works conventions say.

## [Unreleased]

### Added

- phosphor-shell-bar: `Clock.clock` is the source of the time, as in `CalendarPanel`.
- phosphor-shell-widgets: `KeyedRepeater` shows a JavaScript list that a service makes again at each change. Each row
  has a key, and keeps its open parts and its focus. `ListRows.sync()` does this for a `ListModel`.
- phosphor-shell-widgets: `NameOrder.compare(a, b)` compares two names in the order that a person expects, for the
  `sort()` of a list in QML.
- phosphor-shell-desktop: `DesktopPlaces.isSorted()` tells if the icons are in the sort order, for the check mark in the
  menu "Sort by". An icon keeps its cell when its file is away for a moment and a new file comes just then, as during a
  "Replace". (phosphorworks/workspace#287)
- phosphor-service-files: a new library that reads the desktop folder of the user (`XDG_DESKTOP_DIR`).
  `DesktopFolderModel` is a sorted list model that follows the changes of other programs. It shows no file when the
  desktop folder is the home folder, and `state` and `reason` tell why. (phosphorworks/workspace#287)
- phosphor-service-files: `FileActions` makes a folder, an empty text file or a link, renames an entry, and undoes the
  last 50 actions. It works in a thread of its own and never replaces a file. An undo takes back only what the action
  made, and only while it is empty. A new text file goes to the trash then. The model has the role `fileName` with the
  exact bytes of a name. `renameAll()` gives several entries one name and a number, as one step. It steps over each
  name that is taken, and no entry gets the old name of another one. It takes the `fileId` of each entry, and changes
  nothing when a name has another file now. Its result has the old name, the new name and the `fileId` of each entry.
  (phosphorworks/workspace#287)
- phosphor-service-files: the trash of freedesktop.org, in the home and on other disks. `FileActions::moveToTrash()`
  moves several entries as one step, and undo brings them back. `listTrash()` counts the entries for the question to
  the user, and tells their `size` when it could count each part in 2 s (`isSizeKnown`). `emptyTrash()` deletes only
  those, beside the other actions, with `progress()` and `cancel()`. A failure tells when files of an entry are gone
  (`isPartial`). `TrashState` counts the entries for an icon. An entry never goes to another disk, and it stays when its
  place has no trash. (phosphorworks/workspace#287)
- phosphor-service-files: `FileTransferProgress::firstNewName` tells the name of the first new entry while the others
  still run, for its place on the desktop. `FileActionResult::undoFolder` tells the folder that an undo takes entries
  back from, and `fileIds` has the id of a new folder, text file or link. (phosphorworks/workspace#287)
- phosphor-service-files: `isSystemApp` of an entry tells that an app link needs no approval, so that a view shows no
  switch. `AppLinkResult::storeError` tells why the store of the approvals cannot be used.
  `FileOpenFailure::mimeType` tells the type that no app opens. (phosphorworks/workspace#287)
- phosphor-shell-desktop: a card tells when "Always use this app" or "Allow launching" was not saved, and when nothing
  of the trash was deleted. `OpenWithDialog.count` is for several files of one type. (phosphorworks/workspace#287)
- phosphor-service-files: `FileActions` copies files and folders. `copyHere()` takes paths from any place, `copyTo()`
  copies entries into another folder, and `duplicate()` copies in place. A name that is taken gives `conflict()` with
  the data of both files, and `answer()` skips the file or keeps both. `transferProgress()` tells bytes and entries,
  with the copied bytes alone for a rate, and `cancel()` removes the incomplete entry. A complete copy stays when its
  original is gone. A copy gets its name only when it is complete, and it never writes over a file. An undo moves the
  copies to the trash.
  (phosphorworks/workspace#287)
- phosphor-service-files: `FileActions::moveHere()` and `moveTo()` move files and folders. On one disk, this is a
  rename. To another disk, the source is removed only when its copy is complete, checked and written to the disk. A
  source that changed stays (`SourceKept`), also after a change in the same time step of its disk. It stays too when
  the copy read another entry than the recorded one, because another program exchanged them during the copy. A file
  with a time in the future goes too, unless the clock of its disk comes to that time.
  `FileActionFailure::outcome`, `isNewComplete`, `hiddenNames` and `newName` tell what is where after a failure, and
  `targetFolder` tells if the target folder was moved or deleted. `writeError` tells that the disk reported an error at
  the last write of a new one that stays. `canOriginalBeThere` tells that the disk did not show if the original is gone.
  An undo moves the entries back, and `oldFolder` and `oldName` tell where each one goes. What a `cancel()` of the undo
  left can be undone again. (phosphorworks/workspace#287)
- phosphor-service-files: `FileActions::pack()` packs entries of the folder into a new zip archive. The archive gets its
  name only when it is complete and on the disk, and it never replaces a file. A file that changes during the read, a
  pipe, or a name that no archive can hold (`NameNotPackable`, `refusedName`) ends the call with no archive. An undo
  moves the archive to the trash. The library now needs libarchive 3.6. (phosphorworks/workspace#287)
- phosphor-service-files and phosphor-shell-desktop: an archive has a kind of its own, `EntryKind::Archive` and
  `IconKind.Archive`, and its icon shows a package. `isArchiveType()` is the rule. (phosphorworks/workspace#287)
- phosphor-service-files: `rename()`, `moveToTrash()` and `moveTo()` take the id of each file beside its name (role
  `fileId`, `NodeId`). When another program put another file at the name, the action changes nothing and gives
  `ChangedSince`, and the model reads the folder again. A file that comes to the name during the action goes back.
  (phosphorworks/workspace#287)
- phosphor-service-files: `FileProperties` tells the type, the rights and the size of one or several entries, for a
  dialog. `sized()` comes only for a complete size, else `unsized()` comes. Nothing comes after `stop()` or a new
  `read()`.
  (phosphorworks/workspace#287)
- phosphor-service-files: `TemplateList` has the templates of the user (`XDG_TEMPLATES_DIR`), and
  `FileActions::makeFromTemplate()` makes a new file from one. (phosphorworks/workspace#287)
- phosphor-shell-desktop: `PictureSize` reads how many pixels a picture has.
  (phosphorworks/workspace#287)
- phosphor-service-files: `FileClipboard` cuts, copies and pastes files, also between this library and other file
  managers. `readClipboardFiles()` and `writeClipboardFiles()` know the formats of GNOME and KDE and `text/uri-list`.
  A paste is an action of `FileActions`. A cut works once, and after a failure or a stop, only the files that stayed can
  be pasted again. The app reads and writes the clipboard. The result of `rename()` and of its undo now has `oldNames`,
  as the one of `renameAll()`. (phosphorworks/workspace#287)
- **Breaking:** phosphor-service-files: `copyInto()`, `moveInto()`, `copyPathsInto()` and `movePathsInto()` copy and move
  files into a folder icon, which can be a link to a folder. They take its name and its `fileId`, and change nothing when
  the name has another folder now. The folder is opened once, so a link that changes during the work has no effect, and
  the undo works only in that folder. `movePathsInto()` looks at the paths directly after the call, and moves only the
  files that it finds then. `FileClipboard::pasteInto()` takes the name and the id of the icon in place of a path, and
  also pastes files of other programs. `canPasteInto` and `NotIntoFolder` are gone. (phosphorworks/workspace#287)
- phosphor-service-files: `SameDiskFolders` tells which folder icons are on the disk of the desktop, for
  `DesktopIcons.sameDiskFolders`. It looks in threads of its own, so a disk that hangs does not stop the interface. Such
  a folder is missing in the list, and the view then copies. (phosphorworks/workspace#287)
- phosphor-service-files: an action goes on when the disk did a rename and reported an error, such as when it lost the
  answer of its server. When the disk then refuses each look, `reason` tells the name that the entry can have, also
  after `renameAll()`. (phosphorworks/workspace#287)
- phosphor-service-files: `canBeInTrash` tells after a move to the trash and after the undo of a copy or of a new text
  file that the disk failed, and that the entry can be in the trash. `isInTrash` tells after the undo of a move to the
  trash that an entry is still there. (phosphorworks/workspace#287)
- phosphor-service-files: `emptyTrash()` does not delete an entry that the library possibly put into the trash by mistake,
  such as after a fault of the disk. The entry stays in the list, and a failure names it. Its info file tells this, so
  it is true after a restart too. (phosphorworks/workspace#287)
- phosphor-service-files: each failure of `emptyTrash()` tells with `isInTrash` if the entry was seen in the trash, and
  with `isUnsure` if the library possibly put it there by mistake. When a trash moves away during the work, each entry
  that is left has a failure. (phosphorworks/workspace#287)
- phosphor-service-files: `emptyTrash()` counts an entry as deleted when the disk deletes it and reports an error, and its
  info file goes. When no look can tell if the entry is deleted, `reason` says that, and the info file stays. A part
  that the disk deletes and does not find counts as gone too (`isPartial`). (phosphorworks/workspace#287)
- phosphor-service-files: when the disk deletes a part of the source of a move and reports an error, and the rest stays,
  `outcome` is `OriginalPartial`, and not `BothStay`. The same is true when another program takes a part
  away. The undo of a new folder or a new link works after such an error, and so does an action whose hidden test file
  goes with one. (phosphorworks/workspace#287)
- phosphor-service-files: when `emptyTrash()` cannot delete an entry or is canceled, and another entry has the name by
  then, the entry gets a number, such as "trip 2". Its info file gets that name too. (phosphorworks/workspace#287)
- phosphor-service-files: `FileConflictAnswer::Replace` puts the old file in the trash, and the new one gets its name.
  `FileConflict::canReplace` is false when the old file has no trash or when the disk has no safe rename. When one of
  the two files changed since the question, the question comes again. `FileActionFailure::replacedAt` tells where the
  old file is when it did not come back, and `replacedState` tells what the look in the trash showed. An undo brings the
  replaced files from the trash. When a replaced file is not there any more, the undo changes nothing for it, and the
  new one stays. An `emptyTrash()` never deletes the file that an undo brings back at that moment.
  (phosphorworks/workspace#287)
- phosphor-service-files: `AppLinks` starts an app link (`.desktop` file) only when the user allowed its exact content.
  `inspect()` gives the data for the question, and `allow()` saves the approval in the store that the shell names. A
  command that uses `%k` or `%c` needs a new approval for another file name or language. The executable bit does not
  count for `mayLaunch`. A symbolic link to an app of the system that only root can change needs no approval.
  `terminalCommand` is the terminal of the shell, and an app does not get the variables in `removedVariables`.
  `AppLinks` also makes links to apps and to locations, with no dot at the start of the file name. The
  links of Wine start too. Their `Exec` line breaks the specification, and `AppLinkInfo::hasFaultyLine` tells the
  question about it. (phosphorworks/workspace#287)
- phosphor-service-files: `FileOpener` opens entries of the desktop folder with the default app of their type or with a
  chosen app, and lists the apps for "Open with". `setDefaultApp()` changes the default in the `mimeapps.list` of the
  user and keeps all else in it. The rules are those of the MIME applications specification. A file is never executed.
  An app link starts only with its approval, and else goes to no app. Apps that have only a D-Bus name, and most apps
  whose `Exec` line breaks the specification, open files too. (phosphorworks/workspace#287)
- phosphor-service-files: `FileOpener::openAddress()` opens a web page, the trash or another address with no wait in the
  calling thread. `openFolder()` opens the folder itself in the file manager, also when it is the home folder.
  `showInFolder()` and `showOriginal()` select an entry, or the file at the end of a link, in the file manager.
  `DesktopFolderModel::makeFolder()` makes a missing desktop folder in the thread of the model.
  `FilePaste` tells the `entries` of a paste and if it `isMove`, for a card with its progress.
  (phosphorworks/workspace#287)
- phosphor-service-files: `DesktopFolderModel::appIds` tells which installed apps have a link on the desktop, and
  `fileNamesOfApp()` gives the files. `FileActions::moveAppLinksToTrash()` moves only files that are such links at that
  moment. (phosphorworks/workspace#287)
- phosphor-shell-launcher: the menu of an app has "Add to desktop" or "Remove from desktop" when the shell sets
  `hasDesktop` and `desktopApps`. The shell gets `addToDesktopRequested` or `removeFromDesktopRequested`.
  (phosphorworks/workspace#287)
- phosphor-shell-desktop: a new library that decides on which monitor and in which cell each desktop icon stands
  (`Phosphor.Desktop`). `DesktopPlaces` takes any list model of files, saves the places, and gives one model of icons
  for each monitor. The icons of a monitor that goes away come back with it. (phosphorworks/workspace#287)
- phosphor-shell-launcher: `AppsProvider::start()` starts an app and tells why a start fails. `LaunchOptions` has the
  activation token, the terminal of the host and the variables that the app does not get.
  `AppsProvider::setLaunchCallback()` gives the start of a row to the host. `CommandProvider` has
  `setTerminalCommand()` and `setRemovedVariables()`. An app that has only a D-Bus name starts.
  (phosphorworks/workspace#287)
- phosphor-shell-launcher: `AppsProvider::prepare()` looks up an app in another thread and starts nothing. A disk
  that does not answer does not hold the interface in this look-up. `PreparedStart::start()` takes the activation token
  and starts the app. A `StartFailure` tells if the program, the terminal or the working folder is missing.
  `entriesOf()` gives the installed apps of a category in a stable order.
  (phosphorworks/workspace#287)
- phosphor-shell-desktop: `DesktopIcons` shows the icons of one monitor, with previews of pictures, three sizes, a
  selection frame, keys and a field for a rename. `IconSelection` is the selection of all monitors. The view asks the
  app for each action with a signal. (phosphorworks/workspace#287)
- phosphor-shell-desktop: `DesktopIcons.NotAFolder` is a `problem` for a file in the place of the desktop folder. Its
  message has no button. (phosphorworks/workspace#287)
- phosphor-shell-desktop: `FileTasks` tells why a new folder or file is not made, and why an item is not moved to the
  trash. A task with `make` has the kind of the new one, and a task with `isTrash` has the number of the items that
  failed. (phosphorworks/workspace#287)
- phosphor-shell-desktop: `FileTasks` tells why a file is not opened or an app is not started. A task with `open` has the
  name of the item and of the app. With `"terminal"`, it tells why no terminal opened in the desktop folder or in the
  folder icon of `label`. A rename of one item that failed has a card too. (phosphorworks/workspace#287)
- phosphor-shell-picker: `AppearanceLibrary::chooseWallpaper()` with a result function reads the file only in the
  background, so a slow disk does not hold the interface. The result always comes later. `WallpaperError` tells if the
  picture is missing, and why the setting is not saved. (phosphorworks/workspace#287)
- phosphor-theme: `AppearanceStore::saveProblem()` tells a full disk, a read-only disk and a missing right apart.
  (phosphorworks/workspace#287)
- phosphor-shell-desktop: `FileTasks` tells why a picture did not become the wallpaper, in a task with `isWallpaper`.
  A task with the `link` `"file"` tells why a link to an icon is not made.
  `IconMenu.canPin` is false for an app link whose app is not installed. Then the user can only unpin it.
  (phosphorworks/workspace#287)
- phosphor-service-files: `FileOpenFailure::appName` is the name of the app that did not start.
  `FileActionResult::undoNames` has the names of the entries of an undo, also when it failed. Thus an app can name them
  to the user. (phosphorworks/workspace#287)
- phosphor-shell-desktop: F2 on several desktop icons opens one field at the first of them. The app gets
  `renameAllRequested()` with the names in the order of the desktop and with the id of each file. `places.rename()`
  takes the id of the renamed file, and the selection then has the new name only when the folder shows this file. The
  field ends when another file has the name of its icon, or when the user selects other icons on another monitor.
  (phosphorworks/workspace#287)
- phosphor-shell-desktop: Ctrl+X, Ctrl+C and Ctrl+V on the desktop icons ask the app for a cut, a copy and a paste, one
  time for each key press. The icons in `cutNames` and `cutIds` have the look of a cut file.
  `IconSelection` has `keyOf()` and `keysOf()`, which find a file among many by its name and id.
  (phosphorworks/workspace#287)
- phosphor-shell-desktop: The user can drag the desktop icons to another place, also on another monitor, and onto a
  folder or the trash. A text at the pointer tells when a release copies or moves files. The app does this after
  `copyHereRequested()`, `copyIntoRequested()`, `moveIntoRequested()`, `trashRequested()` or `removeRequested()`, and it
  allows it with `acceptsFiles`. (phosphorworks/workspace#287)
- phosphor-shell-desktop: The user can drag the desktop icons to other programs, which copy or move the files. The app
  gives the list of the files with `fileListOf`. (phosphorworks/workspace#287)
- phosphor-service-files, phosphor-shell-desktop: browsers in a sandbox, and programs built on them, can read the files
  of a drag from the desktop, up to 200 regular files. GTK and Qt programs in a sandbox still get only the paths.
  `FileShare` gives them to the desktop portal when the pointer leaves the windows of the shell, and `DesktopIcons`
  takes it as `fileShare`. A program that used the drag keeps the right to read these paths until the user logs out.
  (phosphorworks/workspace#287)
- phosphor-shell-desktop: The user can drag files from other programs onto the free desktop or onto a folder icon, which
  copies them, or moves them with Shift. The app reads the list after `dragListRead()`, answers with `setDragList()` or
  `refuseDragList()`, and does the work after `filesDropped()` or `filesDroppedInto()`. The desktop tells the compositor
  that only a copy is possible, so that the other program deletes no file with Shift. The README tells about a very
  short gap in this. (phosphorworks/workspace#287)
- phosphor-shell-desktop: `DesktopMenu` is the menu of the empty desktop, with New, View and Sort by. It shows the
  values that the app gives and asks for each action with a signal. `PopupMenu` shows any list of entries at a
  position. Each menu and submenu is a popup window, so it can show in front of the windows.
  (phosphorworks/workspace#287)
- phosphor-shell-desktop: `FileTasks` shows a new archive. A task with `archive` has the name of the archive, and a
  failure has one `cause` for all of it. The undo of it is `"newArchive"`. (phosphorworks/workspace#287)
- phosphor-shell-desktop: `IconMenu` is the menu of the selected icons: a file, a picture, a folder, a link to an app or
  to a location, the trash, or several icons. It opens no app that the user did not allow, and it asks the app for each
  action with a signal. (phosphorworks/workspace#287)
- phosphor-shell-desktop: `NameConflictDialog`, `NoTrashDialog` and `EmptyTrashDialog` ask before a file changes, and
  Return and Escape never delete one. `FileTasks` shows the copies and moves that run, and tells what the user must know
  after a bad end, also when the original is gone, or the target folder was moved or deleted.
  (phosphorworks/workspace#287)
- phosphor-shell-desktop: `AllowLaunchDialog` shows all that an app link can start before the user allows it, and
  `OpenWithDialog` selects another app for a file. (phosphorworks/workspace#287)
- phosphor-shell-desktop: `PropertiesDialog` shows the properties of the selected icons. `LinkToAppDialog` and
  `LinkToLocationDialog` ask for a new link. `FileTasks` tells why a link is not made. (phosphorworks/workspace#287)
- phosphor-shell-desktop: `FileTasks` tells that an undo failed, and what stays. The app gives `undo` and `inTrash`, and
  `partial` for an item that came back with only a part of its files. After the undo of a move, it tells where each
  item is, and what is left of the other one. (phosphorworks/workspace#287)
- phosphor-shell-desktop: `FileTasks` tells when the only copy can be incomplete, and when the disk reported an error at
  the last write. The app gives `isIncomplete` and `hasWriteError`. (phosphorworks/workspace#287)
- phosphor-shell-desktop: `FileTasks` tells after a move or a copy that the original can still be there, when the disk
  did not show it. The app gives `originalCanBeThere`. (phosphorworks/workspace#287)
- phosphor-shell-desktop: `FileTasks` tells after a "Replace" that failed if the old file is in the trash. It tells
  that also when the undo of a "Replace" changed nothing. The app gives `oldInTrash`. (phosphorworks/workspace#287)
- phosphor-shell-desktop: `FileTasks` tells what is still in the trash after "Empty the trash", and which items the user
  must check there. (phosphorworks/workspace#287)
- phosphor-shell-desktop: `FileTasks` tells when only a part of several files got a new name.
  (phosphorworks/workspace#287)
- phosphor-shell-picker: `WallpaperSurface.content` shows an item on the wallpaper, such as the desktop icons. The
  surface then takes the pointer, and the keyboard on demand. (phosphorworks/workspace#287)
- phosphor-shell: `PopupWindow.popupAlignment` puts the popup at a corner of the anchor, and `autoDismiss` closes it
  at a press outside.
- phosphor-shell-control-center: a tile for keep awake, when the host has the page `awake`. It and do not disturb show
  their end in place of their name (`awakeUntil`, `focusUntil`), and do not disturb opens the page `focus` of the host.
  The last tile fills its row when it has no pair.
- phosphor-shell-bar: `TimedPanel` is the page of a setting that can end by itself, with a switch and the times.
- phosphor-shell-notifications: the notification center tells that do not disturb is on and when it ends
  (`doNotDisturbUntil` of the backend), with a button that turns it off.
- phosphor-theme, phosphor-shell-bar: the status icon `awake` (keep awake) is a cup. It is second by default, and it
  shows while it is on. A saved `statusOrder` with no `awake` keeps its order and gets the icon after its neighbor.
  `AppearanceStore` accepts a new `statusOrder` only with all ten icons, so a host that writes the order must know
  `awake` too.
- phosphor-shell-power: `SessionHold` is the dialog when an app or a program of the system holds a logout, a restart or
  a shutdown, and `SessionHoldSurface` shows it above the shade. With `PowerMenu.hostEnds`, the host gets
  `endRequested()` for these actions, so that it can ask the apps first. It gets `sleepRequested()` for Sleep and
  Hibernate.
- phosphor-service-session: `SessionHost.Blocked` tells that a program blocks an action that the computer can do.
  `PowerMenu` shows such an action when `hostEnds` is true. Before, the answers of systemd 263 during a block were
  unknown, and the menu hid Restart and Shut down. An answer that is still unknown is in the log.
- phosphor-shell-lock: with `LockScreen.ending`, the power menu of the lock screen lets the host ask the apps first. A
  message tells that an app has unsaved work or that a program blocks the action, without a name. Restart and Shut down
  stay in the menu during a block.
- phosphor-shell-lock, phosphor-shell-power: the message of the lock screen has the text size of the user.
  `SessionHoldSurface.textScale` sets it for the dialog of the unlocked session.
- phosphor-service-session: `SessionHost.shutdownBlocked` and `sleepBlocked` tell what the programs block.
- phosphor-shell-control-center: `ControlCenter.refusal` shows why the host did not change a tile, at the end where
  the panel grows. `ControlCenter.growsUp` tells that end, and it follows the edge of the bar.
- phosphor-shell-control-center: with `ControlCenter.hostTileIds`, the host changes the setting of the Wi-Fi and
  Bluetooth tiles itself. The tile asks with `tileChangeRequested()`.
- phosphor-shell-control-center: the Bluetooth tile shows and changes all adapters, not only the first one.
- phosphor-shell-bar: the Bluetooth page starts with an adapter that is on, and names the adapter when there are more. The
  Bluetooth widget of the bar shows Bluetooth as on when one adapter is on.
- phosphor-shell-bar: `BluetoothPanel.adapterRequested()` tells the host that the user turns an adapter on or off, before
  the page does it.
- phosphor-shell: `Workspaces.renameWorkspace()` gives a workspace a name, and `renameFinished()` tells the end.
  ext-workspace-v1 has no request for it, so the host sets the function with `Workspaces::setRenameFunction()`.
  `canRenameWorkspace` is false without one. (phosphorworks/workspace#229)
- phosphor-shell-bar: the user can rename a workspace in the window map, with the pen button or with F2. Both are there
  only when `Workspaces.canRenameWorkspace` is true. (phosphorworks/workspace#229)
- phosphor-shell-bar: `BarHost.overviewAvailable` and `MapPane.overviewAvailable` hide the button of the overview when the
  compositor has none.
- phosphor-shell-dashboard: `Cheatsheet.overviewAvailable` leaves the action of the overview out of the shell actions.
- phosphor-shell-bar: `ToastDrawerCard` has the button "Read full message" when the text or the title of a message of the
  shell does not fit. `fullMessageRequested()` tells the host which message the user wants. (phosphorworks/workspace#251)
- phosphor-shell-notifications: `NotificationCenter.openId` opens the card of one notification with the center, and
  gives it the keyboard. (phosphorworks/workspace#251)
- phosphor-service-notifications: `Notification::sender()` gives the bus name of the program that sent a notification.
  A host can find out with it whether the message is from a program of the session itself. (phosphorworks/workspace#251)
- phosphor-shell-bar: `ToastDrawerCard.fromSystem` shows up to three lines of the text, for a message of the shell
  itself. The host sets it from what it knows, and never from the data of a notification.
- phosphor-shell: `ShellEngine::isReloadPending()` tells that a reload waits, so that a message can come after it.
  (phosphorworks/workspace#251)
- phosphor-shell-picker: `AppearanceLibrary` has `storePreset()`, `addPresetFile()`, `writePresetFile()`,
  `deletePreset()` and `refreshPresets()` for a caller that shows no dialog. They give the reason of a failure, and
  replace a look or a file only on request. `chooseWallpaper()` can tell its result to the caller.
  (phosphorworks/workspace#207)
- phosphor-theme: `AppearanceStore` follows the edits of the user in its file after `followFile()`. A file that cannot
  be read changes no setting. A value that is not valid keeps the value from before, and the other changes count.
  `fileMistake()` gives a message with the reason in both cases. `setFileHeld()` keeps the changes of the file for
  later, for example while the session is locked. After `followFile()`, `applyPreview()` also keeps the changes that
  the file got during the preview. (phosphorworks/workspace#207, phosphorworks/workspace#251)
- phosphor-shell-notifications: `NotificationRulesModel` follows the edits of the user in its file after `followFile()`.
  A file that cannot be read changes no rule. A value that is not valid keeps the one from before, and the other
  changes count. `fileMistake()` gives a message with the reason, and `setFileHeld()` keeps the changes for later.
  `load()` treats a wrong value in the same way, so a time that is too large is no longer the largest time.
  (phosphorworks/workspace#207, phosphorworks/workspace#251)
- phosphor-shell-notifications: `NotificationRulesModel` has `saveRule()` and `saveRemoval()`. They write the file
  first, and change nothing when that fails. `loadIfChanged()` takes the edits of the user from the file.
  (phosphorworks/workspace#207)
- phosphor-shell-bar: `OsdDrawerPanel` has the kind `micLevel`, the level of the microphone.
  (phosphorworks/workspace#205)
- phosphor-shell, phosphor-shell-bar: a choice of the mode, or of a layout for it, in the map panel
  turns the placement of the desktop on again. A message near the choice tells why the mode does not come on. The mode
  can be off for all screens, the whole screen or the activity. A rule can set another mode. The mode can also have no
  layout, or the save can fail.
  `PlacementMapScreen` has `modeFault`, `refusedMode` and `clearModeFault()` for that, and `PlacementChoice` has the
  text in `refusal`. A choice needs a placement host that has the call `assignments.choose`.
  After a choice of tiling with no algorithm, `menuModel` lists the algorithms while the message shows. After
  the first `refreshMenu()`, it now follows each change of the mode, also from "off".
- phosphor-service-mpris: `MprisHost::currentPlayer` is the player that a shell shows and that a command without a name
  means. A selection and the start of a player change it. (phosphorworks/workspace#205)
- phosphor-service-mpris: `MprisPlayer::hasVolume()`, `hasShuffle()`, `hasLoopState()` and `canSetPosition()` tell
  what a player can do. Some players do not have these properties. (phosphorworks/workspace#205)
- phosphor-shell-bar: `OsdDrawerPanel` has the kind `text`, a line of text with an `icon`. (phosphorworks/workspace#205)
- phosphor-shell-widgets: `IconNames.ofDesign()` gives the icon of `Phosphor.Design` for a name of freedesktop.
- phosphor-theme: `AppearanceStore::saveProgramChange()` saves a change that the program makes in an open preview. The
  notice about the settings that were not valid stays, and only an apply of the user clears it.
- phosphor-theme: the notice about the settings that were not valid and the copy of the original file comes back at the
  next start, until the user applies a change. `<path>.notice` holds it. It does not come back when the copy is gone.
- phosphor-theme: `AppearanceStore::checkSetting()` tells why a setting does not take a value. `error()` now names the
  setting and, for most settings, the values that it takes, in place of "Invalid appearance settings.".
- phosphor-shell: `ShellEngine::setReloadHeld()` makes each reload wait, for example while the session is locked.
- phosphor-shell-widgets: `WindowPlaces` tells the windows of a placement map, their places in a picture of the screen,
  and where a drag puts them. `WorkspaceNavigator` uses it. `PlacementChoice` is the choice of the placement mode.
- phosphor-shell: `PlacementMapScreen::windows` has the windows of the desktop also with placement off. They have no
  place, as a window in no zone. `moveCell` moves no column of a strip onto itself.
- phosphor-shell-widgets: a window of `WorkspaceNavigator` has the dot also when a window behind it in its zone wants
  attention.
- phosphor-shell-widgets: the picture of `WorkspaceNavigator` has the dot on the front window of a tab group for a window
  behind it that wants attention.
- phosphor-shell: a window of a scrolling map has its own part of its column, and the key `hidden` for a tab that is
  behind another tab. A column with only minimized windows has them in `windows`.
- phosphor-shell: `PlacementMapScreen::windows` has `zoneIds` for each window of a snapping map: all the zones that it
  fills, also when another window is in front of it.
- phosphor-shell-widgets: `HoverCover` is the look of the pointer on a control. A `WindowMapTile` has `takesWindow` for an
  empty zone that a click fills.
- phosphor-service-pipewire: `PwNode::writeFailed` tells that a write of a volume or a mute state failed.
  `PipeWireConnection::operationFailed` then has the sentence for the user.
- phosphor-service-brightness: `BrightnessDevice::writeFailed` tells that the device did not confirm a brightness.
- phosphor-shell-control-center: `SliderTile.subject` is the device of the level, `patience` is the longest time that it
  needs to answer, and `refuse()` shows its level again.
- phosphor-shell-widgets: `SliderLink` links a slider to a host that can answer late. The slider shows the newest value
  of the user until the host answers it.
- phosphor-shell-widgets: `AppIcon` shows the icon of an app in its own colors.
- phosphor-shell-bar: the window map shows the windows that float, also while no placement is on. A drag moves a window
  to a workspace, and a drag from the list of the names moves a window that is not on the picture.
- phosphor-shell-bar: the window map marks an urgent window, also on its workspace and in the list. The list shows
  which windows are minimized, and on which side of the screen the other hidden ones are. A drag has a card with the
  name of the window, and the zones show their numbers. A frame shows the screen while the user moves the strip.
- phosphor-shell-widgets: `WorkspaceNavigator` has `appsModel`, the list of the apps that tells the icon of each window.
  `MapPane` of phosphor-shell-bar sets it to `AppRegistry`.
- phosphor-service-icontheme: `IconThemeResolver::followsTextColor()` tells that an icon leaves its text color to the
  desktop.
- phosphor-service-sni: `StatusNotifierItemModel` has the roles `iconIsMask`, `overlayIconIsMask` and
  `attentionIconIsMask`, and `StatusNotifierItem` has functions with the same names. They tell that an icon leaves its
  one color to the desktop, so a host can draw it in its text color.
- phosphor-shell-widgets: `RoundClip` cuts its content to a rounded rectangle with a smooth edge. With the software
  renderer, it shows the content with square corners.
- phosphor-shell: `SystemStats` has a constructor that takes the proc and the sys directory, as `SystemStatsReader`
  has.
- phosphor-theme: the setting `paletteScreen` names the screen whose wallpaper the palette follows. Before, the palette
  could follow the wallpaper of a screen that is not connected. `WallpaperService::setAppearance()` takes that screen as
  its second argument.
- phosphor-theme: the setting `accent` (`blue`, `cyan`, `purple` or `rose`) chooses which of the four colors of the
  palette is the accent. The default is `blue`, the primary color of the palette. The keyboard focus stays on the
  secondary color. `AppearanceStore.palette.accents` has the four colors.
- phosphor-theme: the palettes `midnight`, `ember-bright`, `paper` and `fjord`, each with a dark and a light mode.
  `AppearanceStore.choosePalette()` uses one of them, and `choosePaletteSource()` changes between the library, the
  wallpaper and the saved palette. `AppearanceStore.savedValues` has the settings without the changes of a preview.
- phosphor-shell-picker: `AppearanceLibrary.imageSize()` gives the size of a picture in pixels, for the Wallpaper page.
- phosphor-shell-picker: the Bar page has the settings of the tray, the status icons and the system numbers. A host
  gives the apps of the tray in `AppearanceWorkspace.trayApps`.
- phosphor-shell: `WallpaperService::dropAppearanceSeed()` removes the wallpapers of the old standalone file after the
  appearance has them.
- phosphor-theme: the setting `colorMode` (`dark` or `light`) is the mode of the shell. `material` is `glass` or
  `solid`, and has no mode.
- phosphor-shell-picker: the pages of Appearance have a control for the color mode, for the dock and the apps, and for
  "Panels join the bar". A host gives `AppearanceWorkspace.colorMode` and `AppearanceWorkspace.barPreview`.
- phosphor-shell-picker: `AppearanceLibrary::clearWallpaper()` goes back to the picture that the shell draws. The
  Wallpaper page has a "Default" picture for it.
- phosphor-shell-bar: the dock shows Downloads and the trash after the apps. A press opens the place in the file
  manager. The settings `dockDownloads` and `dockTrash` hide them.
- phosphor-shell: `Workspaces.entries` is the list of the workspaces. The `name` of an entry is empty when the user
  gave none, also for a compositor that sends "Workspace 2" or a number.
- phosphor-shell: `PlacementMapScreen.occupied` tells that the desktop has a window. On a map of another desktop, a
  floating window counts too.
- phosphor-service-icontheme: `IconThemeResolver::isMask` tells if an icon has one neutral color, so that a host can
  draw it in its text color.
- phosphor-service-sni: `DBusMenuModel` has the role `iconIsMask` for the icon of an entry.
- phosphor-shell-widgets: `PlainToolTip` draws its text as it is, with no markup. The tooltips of quick settings, the
  system numbers, the tray, the calendar, the notifications and the workspace map use it. A name of a network, a device,
  an app or a window, and the detail of an event, come from outside. It fades in and out.
- phosphor-shell-lock: `LockKeyboard.layoutCode` gives the short code of the active layout, and
  `LockKeyboard.layoutCount` gives the number of layouts.
- phosphor-shell-bar: `ToastDrawerCard` shows the action buttons of a notification and sends the choice with
  `actionRequested(notificationId, key)`. It also shows the icon of the app, the time, and a line for the time that is
  left (`timeoutProgress`, `paused`, `hovered`).
- phosphor-shell-bar: `OsdDrawerPanel` has the kinds `keyboard`, `profile` and `track`, with the new properties `text`,
  `subtext` and `profile`. A host that reuses one panel sets them for each display.
- phosphor-shell-bar: `BarHost.ownBodyOpen` is true while the overflow menu or the map shows, so that a host opens no
  popup over them.
- phosphor-shell-launcher: `ActionsProvider` lists the actions that a host gives it, and `triggered(id)` tells the host
  which one to run.
- phosphor-shell-lock: the power menu of the lock screen has Hibernate, when logind can do it.
- phosphor-shell: `PanelWindow.raised` moves the surface of a panel to the Overlay layer, above fullscreen windows,
  and keeps the exclusive zone of the layer it rests on. The engine sends it at once through `set_layer`.
- phosphor-shell-bar: `BarHost` raises itself while it shows a drawer that the user opened, the overflow menu or the
  map, so that a fullscreen window no longer covers them.
- phosphor-shell-bar: `TransientSurface` shows the OSD and the arrival toast of a `BarHost` while a window covers the
  band (`BarHost.covered`). It is a surface on the Overlay layer with no exclusive zone and no keyboard focus, and only
  the card of a toast takes the pointer. The panel shows alone, in a complete shape, and the bar stays below the
  window. While the band is on screen, the panel is a part of its shape. A `drawerSpec` marks such a panel with
  `transient`.
- phosphor-shell: `Toplevels.fullscreenOutputs` names the outputs that show a fullscreen window.
- phosphor-theme: `AppearanceStore.roles` is the one source of the shell colors: the roles of Material and the four
  stops of the spectrum. A host gives it to Phosphor.Design's `Theme.palette`, and `Appearance` and `Theme` read the
  same roles. `AppearanceStore.backdropLuminance` is the mean luminance of the wallpaper, and `backdropLuminanceLow` and
  `backdropLuminanceHigh` are the luminance of its darkest and its lightest part (the 1st and the 99th percentile).
  `ThemeSync` gives the three values to Phosphor.Design's `Theme`. They are -1 unless the palette is `wallpaper`.
- phosphor-theme: the wallpaper palette comes from matugen. The new settings `wallpaperScheme` (default `auto`) and
  `surfaceTint` (`off`, `low`, `medium` (the default), `high`) choose the scheme type and the tint of the grounds.
  `auto` chooses `neutral` only for a gray wallpaper (a mean OKLab chroma below 0.015), `content` for a muted
  wallpaper with color (a colorfulness below 33 and a chroma of 0.035 or more), and `tonal-spot` for the others. A
  dark wallpaper with a little color is `tonal-spot`, because `content` gives it gray grounds. The tint gives each
  ground the hue of the key color and its chroma (12 to 30 in CIELAB), up to a share of the most that sRGB has, and
  keeps the tone, so every contrast stays. A neutral or a monochrome scheme keeps its gray grounds and gets a gray key
  color. `WallpaperScheme` has these functions, and `measure()` gives the chroma and the two percentiles.
- phosphor-theme: `MatugenRunner.type` sets the scheme type, and `schemeReady` gives both modes.
- phosphor-theme: `Appearance.glassSurface` is the color of a translucent surface. With the wallpaper palette, its
  lightness moves for the wallpaper behind it, so text keeps its contrast. The glass of the wallpaper palette has an
  opacity of 0.78 and lets the wallpaper show through: its gray moves toward the wallpaper, at most 0.6 of the way in
  the dark mode and 0.12 in the light mode, while the text and the muted text keep 4.7:1 over the lightest part (dark
  mode) or the darkest part (light mode) of the wallpaper, or over its mean when that is worse
  (`WallpaperScheme::openGlassSurface()`). When no share passes, the glass becomes more opaque. Until the two parts are
  known, the opacity stays 0.95 (0.96 in the light mode). `Appearance.danger`, `success` and `warning` are the status
  colors.
- phosphor-shell-picker: `AppearanceLibrary` measures the wallpaper and runs matugen for the wallpaper palette. The
  Style page has the scheme type, the surface tint and a "follow the theme" focus choice.
- phosphor-theme: `Appearance.wallpaperStops()` and `Appearance.primaryWallpaper` give the colors that the shell takes
  from a wallpaper. The swatches of the picker show them.
- phosphor-theme: `AppearanceStore` has `light`, `primaryWallpaper`, `wallpaperSchemes` and `surfaceTints`. The roles
  give their mode in a `dark` key. `roles` changes, and `rolesChanged` comes, only when a role changes, so a setting
  that is not a color costs about half as much. `palette` has its own `paletteChanged` for the same reason.
  `surfaceTintApplies` tells when the tint changes the grounds. `notice` names the saved values that took their
  defaults. `sanitize()` is the check of a saved file, which saved looks share.
- phosphor-theme: `Appearance.focus` and `Appearance.target` are the focus ring and the drop target. A host binds them
  to Phosphor.Design's `Theme.focus` and `Theme.target`, so the focus choice reaches the shell's own focus rings.
- phosphor-shell-widgets: `ThemeSync` holds these bindings between the appearance store and Phosphor.Design. A shell,
  a preview and each example hold one. The host gives the reduced motion of the platform in `reducedMotion`. The
  holder is the source of the colors, so `ThemeSync` turns off `Theme.followDesktop`.
  Phosphor.Widgets now depends on Phosphor.Design. Phosphor.ControlCenter also depends on it, for the room of a
  focus ring.
- phosphor-shell-widgets: `FocusRing` is the keyboard focus of a filled control: 2 px of `Appearance.focus` outside
  the control, with a 2 px gap of the ground. It shows while its `control` has visual focus. The switches, the check
  boxes, the focus swatches and every slider knob use it, so the ring shows when the fill is the focus color. A
  selection or state border, such as a chosen tile, the active workspace or a selected day, stays when its control
  has focus, and the ring goes outside it. Lists that clip leave room for the ring, and the cards and the scroll bars
  keep their places.
- phosphor-shell-widgets: the workspace navigator is one Tab stop. Tab or Backtab into the window list
  shows the ring on the selection. A click shows the selection in the text role. When the window of the selection goes
  while the list has the focus, the next selection keeps the ring. A screen reader finds the window list as a list
  named "Windows", with the title of the selected window.
- phosphor-shell-control-center: the mute button, the slider and the details button of a slider tile are its Tab
  stops, each with a ring. The tile itself is no Tab stop, and a screen reader finds one slider in it. The arrow
  keys, the wheel and the increase and decrease actions of a screen reader move the slider by a twentieth of the
  range. The wheel steps once for each 120 units, so the small events of a touchpad add up to one step. A pause or
  a change of direction starts a new sum. A drag gives any value, and so does a screen reader that sets the value.
  Each step adds to the last value that the tile sent, until the host echoes it or sends a different value. Thus a
  host that echoes late does not stall the level, and the level ends at the last value that the user asked for. An
  echo can differ from the sent value by `SliderTile.echoTolerance`, which covers a host that reports whole percent.
  The brightness tile adds half a level of its device. A step that gives no new value sends nothing, and a step up
  never lowers a level past the end of the range. An unavailable tile sends nothing.
- phosphor-shell-control-center: a detail view gives the focus back to the control that had it. A key, such as
  Escape, gives it back with its ring. A click gives it back with no ring, and the next Tab goes on from that
  control. `DetailPanel.dismissed` gives the reason, and so does `QuickDetailFrame.backReason` of
  phosphor-shell-bar. The reason comes from the key or the click on the back button, not from the focus of the
  button. The body and the details button of a tile are each a Control, so each knows the reason of its focus. The
  back button of `DetailPanel` shows its focus with a ring outside it.
- phosphor-shell-control-center: the header buttons of the control center show their whole rings, and keep their
  places.
- phosphor-theme: a library palette needs only a surface and a primary color. The roles that it leaves out come from
  the ones that it has, and its text keeps its contrast. `AppearanceStore::applyPreview()` fails with an error outside
  a preview. The wallpaper palette and traits that come for the saved wallpaper during a preview stay after it, also
  in the file. `AppearanceStore::unreadable()` tells when the last read of the file failed, and
  `ShellPalette::fromSettings(settings, roles)` takes roles that the caller computed.
- phosphor-theme: `AppearanceStore.contrast()` and `isLightGround()` give the checks of `ShellPalette` to QML.
- phosphor-shell-picker: `AppearanceLibrary.notice` names the saved looks that were left out and the looks whose
  values were reset, and the copy of the file. The Appearance workspace shows the notices on their own line.
- phosphor-shell: `PlacementMap` accepts per-window `frameGeometry` through `setWindowFrameGeometry()`,
  `clearWindowFrameGeometries()`, and `setWindowMetadataSnapshot()`. `PlacementMapParser::parseDesktopWindows()`
  projects supplied frame geometry onto the work area for inactive tiling and scrolling desktops. It falls back to
  `stackedColumns()` when no usable frame geometry exists.
- phosphor-service-sni: `StatusNotifierItem` requests a Wayland `xdg-activation-v1` token through
  `PhosphorWayland::XdgActivation` and sends `ProvideXdgActivationToken` before `Activate`, `SecondaryActivate`, and
  `ContextMenu`. It handles the `NewMenu` signal to refresh `Menu` and `ItemIsMenu` and exposes `windowId` (`WindowIdRole`).
- phosphor-theme: `PaletteGenerator` generates Phosphor dark and light palettes from wallpapers in-process with a
  contiguous 3D Wu quantizer and OKLCH scoring. It enforces WCAG contrast and ground luminance ordering and exposes
  the same properties and signals as `MatugenRunner`.
- phosphor-theme: `TemplateFanout` renders external app templates from a JSON manifest (`templates.json`) and writes
  each output atomically without running shell commands.
- phosphor-shell-picker: `RetintController.templateManifestPath` and `defaultTemplateManifestPath` run
  `TemplateFanout` asynchronously when `commit()` publishes a palette.
- phosphor-shell: `PlacementMap` and `PlacementMapScreen` add `availableModes`, `modesKnown`, `modeId`,
  `refusedModeId`, `modeDescriptor`, `modeDescriptorFor()`, `setPlacementModeId()`, and `invokeModeAction()`. They
  discover loaded modes through `modes.list()`, follow `modes.changed` and `modes.stateChanged`, and fall back to
  `placement.status()`. Custom modes list presets and actions from `modes.state()`. (phosphorworks/workspace#195)
- phosphor-shell-dashboard: `ShortcutReferenceStore` and `ShortcutReferenceModel` add `availableModes`, `modesKnown`,
  `sections`, and `canonicalScope()`. Sidebar sections and scope masks follow runtime modes and keep only `general`
  and `shell` when no modes are loaded. (phosphorworks/workspace#195)
- phosphor-service-clipboard: `ClipboardFormats` reads the formats that an app names from the clipboard, and writes
  contents to it. Together with `FileClipboard` it cuts, copies and pastes files between programs. It gives no contents
  when a format is empty, is larger than 4 MiB or cannot be read. (phosphorworks/workspace#287)

### Changed

- phosphor-service-polkit: `PolkitAgent::registerAgent()` returns at once and gives no value. `registeredChanged()` or
  the new signal `registrationFailed()` tells the result.
- phosphor-shell-notifications: `NotificationRulesModel` is in the new shared library `PhosphorShellNotifications`, so a
  program can use the rules of the apps without the QML module. The package, the header and the QML type keep their
  names. (phosphorworks/workspace#28)
- phosphor-service-polkit: the build needs the headers of polkit (`polkit-gobject-1`).
- A held Space, Return or Enter is one press for each button of the shell, also for the ones that a module draws itself.
  Before, a held Space pressed most of them again for each repeat of the key. The buttons for the month before and after
  of the calendar go on while the user holds Space or the pointer. (phosphorworks/workspace#287)
- phosphor-shell: one press of Escape closes one thing, also when the user holds the key. Before, a held Escape closed
  a menu, a reply or the new name of a workspace, and then also the surface below it. `ShellEngine` drops the repeats of
  Escape in each `QQuickWindow` of the program. (phosphorworks/workspace#287)
- phosphor-shell-widgets, phosphor-shell-bar, phosphor-shell-dashboard: `PlacementChoice`, `WorkspaceFacts`, `MapPane`,
  `PlacementMap`, `Cheatsheet`, and `ShortcutSidebar` render dynamic mode choices, descriptors, presets, and actions.
  When no modes are loaded, `PlacementChoice` hides itself and `MapPane` recovers keyboard focus.
  (phosphorworks/workspace#195)
- **Breaking:** phosphor-shell-launcher: the menu that pins or unpins an app is the `ContextMenu` of `Phosphor.Design`.
  Before, it was the plain menu of Qt, a white box in the dark mode too. `LauncherResultRow` has no `catalog` now. It
  emits `menuRequested(position)` on a right-click, and the owner of the row shows the menu.
- phosphor-shell-widgets: `ThemeSync` gives the text size of the user to `Metrics.textScale` of `Phosphor.Design`. All
  texts of the shell follow it now, also the ones in the controls of the design. A host with a `ThemeSync` must not
  multiply a size of `Metrics` by `Appearance.textScale`. The text of a surface in a program with no `ThemeSync` has the
  size of the design.
- phosphor-shell-widgets: `PanelMessage` is in `Phosphor.Widgets`, not in `Phosphor.Bar`, so that Quick Settings can use
  it too.
- phosphor-theme: in the light mode, the glass of each palette except the wallpaper palette has the opacity 0.99, not
  0.93. A dark wallpaper made the bar and its panels gray, and a resting button on them was almost not visible.
  (phosphorworks/workspace#251)
- phosphor-theme: each entry in `FanoutResult::errors` is a reason that a host can show to the user, such as
  `in template 2, output must be text`. The name of the manifest is only in the log. `TemplateFanout::run()` also takes
  a manifest that the host read itself, and `manifestMistake()` tells why it can render nothing.
  (phosphorworks/workspace#251)
- phosphor-service-clipboard: `ClipboardService::clear()` and `remove()` return false and keep the entries when they cannot
  change the files. Before, a failure had no message, and the text stayed on the disk. (phosphorworks/workspace#207)
- phosphor-shell-notifications: `NotificationCard` has no tooltip with the date and the time. The tooltip was above the
  whole card. A screen reader still gets the date and the time.
- phosphor-theme: `AppearanceStore::error()` tells the reason when the file cannot be read, and the line if there is
  one. `setValues()` with a map from before a read of the file makes only its changes. (phosphorworks/workspace#207)
- **Breaking:** phosphor-shell: `PlacementMap` uses the placement host over its socket (`phosphor-placement`) and not
  over D-Bus, so it works with each host of that socket. A host that has only the D-Bus service gives no map. The reads,
  the actions, the menus and the drop proxy use the socket. The choice of a mode or a layout needs `assignments.choose`,
  which the host has from version 1.3 of the interface. A new windows table takes the place of the reads per desktop.
  Without a snapshot of the shell, a screen with zones shows the focus of the host. (phosphorworks/workspace#200)
- **Breaking:** phosphor-shell: `PlacementMapParser` takes `QJsonObject` and `QJsonArray` and no text, in the form of the
  placement host. `tileRectsFromJson()` needs the screen. `dropProxy()` gives a `QJsonObject` and takes the place of
  `dropProxyJson()`.
- **Breaking:** phosphor-shell: `PlacementMap.h` no longer includes `PhosphorProtocol`, and the CMake package does not
  find or link it for its users. A project that uses `PhosphorProtocol` must find and link it itself.
- **Breaking:** phosphor-shell-dashboard: `ShortcutCatalog` reads the shortcuts with `placement.shortcuts()` from the
  socket of the placement host, and not over D-Bus. A host that has only the D-Bus service gives no shortcuts. The rows
  no longer have `categoryOrder` and `rowOrder`. (phosphorworks/workspace#200)
- **Breaking:** phosphor-shell-bar: `MediaPanel` and the widget `Media` have no `MprisHost` of their own. They show the
  current player of the `MprisHost` that the program gives them, in `mpris` or as the context property `MprisRegistry`.
  `MediaPanel.selectedPlayer` is gone, and `players` is read-only. The widget now shows the same player as the panel.
  Before, it always showed the first one. (phosphorworks/workspace#205)
- **Breaking:** phosphor-shell-dashboard: the rows of `ShortcutReferenceStore` for the panels have new IDs, which
  `shellBindings` uses too. `control-center.toggle` is `panels.quick-settings`, `notify.toggle` is
  `panels.notifications`, `power.toggle` is `panels.power` and `picker.toggle` is `panels.appearance`.
- phosphor-shell-widgets: `WindowMapCard` shows the icon of an app as the other parts do, with the same fallback. A row
  has no arrow for a window outside of the screen.
- phosphor-shell-bar: the logo of `LauncherButton` has the color of the wallpaper with a wallpaper palette, and the color
  of any other palette that is not the brand. Before, it was always cyan.
- The build needs CMake 3.24 or later, because phosphor-components needs it. Before, it needed 3.23. A project that builds
  a library of this repository from source needs the same version.
- phosphor-shell-bar: `MapPane` has the new design of the window map: the screen in its real shape, the names of the
  windows, and a small picture of each workspace. It is 640 px wide. Screen readers get the keys and the state of each
  window, because the key hints are not on the screen. The owner sets `menuFocused`, and `windowsRequested` tells it
  that the user goes back to the windows.
- phosphor-shell-bar: a right click on the layout chip opens the page of the layouts again after the user went back to
  the windows. Before, it did nothing until the map closed.
- phosphor-shell-widgets: `WorkspaceNavigator` shows the strip of a scrolling workspace in the sizes of the screen. The
  mouse moves a window, and the wheel, a finger and the buttons move the strip. It takes the windows that float in
  `floating`, and the workspace below a drag in `dropDesktop`.
- phosphor-shell-dashboard: "Assigned only" in `Cheatsheet` is the `CheckBox` of `Phosphor.Style`, as in the design.
- phosphor-shell-notifications: the spaces of a card are those of the design. A closed card has only the button that
  dismisses it. A press, Enter or Space opens it. Undo is in the middle of the bottom row.
- phosphor-shell-widgets: `ThemeSync` gives the settings `uiFont` and `monoFont` to `Metrics` of `Phosphor.Design`, and
  gives the faces that come back to `Tokens`. The texts of both modules follow a change at once. An empty value, or a
  family that is not installed, is the bundled Manrope or JetBrains Mono.
- phosphor-theme: `Tokens.font_family_ui`, `Tokens.font_family_mono` and `Tokens.font_weight_demibold` are writable, and
  `ThemeSync` sets them. In a program with no `ThemeSync` they are the fonts of the system.
- phosphor-shell-widgets: `AudioSpectrum` uses `PhosphorAudio::PipeWireSpectrumProvider` instead of
  `CavaSpectrumProvider`.
- **Breaking:** phosphor-shell-picker: `AppearanceLibrary` generates wallpaper palettes in-process with
  `PaletteGenerator` instead of spawning `matugen`. `AppearanceLibrary::paletteGenerator()` replaces
  `AppearanceLibrary::matugen()`, and `RetintController` adds `templateManifestPath` and
  `defaultTemplateManifestPath`.
- **Breaking:** phosphor-theme: the material `light` is now the mode `light` with the material `solid`, and the setting
  `darkMaterial` is gone. The store moves an old settings file, a saved look and a preset. The bar and its panels keep
  their look. The Appearance window, which was translucent in the light mode, is now opaque there.
- phosphor-theme, phosphor-shell: the time between two system numbers is any whole number of seconds from 1 to 10.
- **Breaking:** phosphor-shell-picker: `ThemePresets` lists the palettes Phosphor (the default one), Midnight, Ember,
  Paper and Fjord in place of Dark and Light. The Ember preset keeps its own colors (`ember`). An included palette has an `id` and no tokens, and `swatches` has six
  colors. `darkPalette()` and `lightPalette()` are gone. A saved look with one of them keeps its colors.
- phosphor-shell-picker: the Wallpaper page shows the pictures as a ribbon or as a library, with the screens and the
  options at the top. `AppearanceWorkspace` is 920 px wide and as high as its page.
- **Breaking:** phosphor-shell-picker: the pages follow the design language. They use the rows of `Phosphor.Design` and
  the controls of `Phosphor.Style`, have no slogans, and show Apply and Revert only during a preview. The picker links
  `Phosphor.Style` of phosphor-components.
- **Breaking:** phosphor-theme: the setting `gap` is a copy of the gap between windows of the compositor, which the host keeps the
  same. Its default is 8 px and its range is 0 to 200 px. A preset, a saved look and an imported look no longer
  change it, and a change of it does not emit `geometryChanged`.
- phosphor-shell-widgets: `ThemeSync` no longer sets `Metrics.spread` of Phosphor.Design from `gap`. The space between
  the surfaces of the shell comes from the design and does not follow the gap between windows.
- phosphor-shell-picker: the Style page shows "Gap between windows" only when the host sets
  `AppearanceWorkspace.windowGapAvailable`. `AppearanceWorkspace.fallbackWallpaper` is the picture that the previews
  show while the user chose no wallpaper.
- phosphor-theme: the default palette (`spectrum`) has the colors that Phosphor.Design has with no palette, in the dark
  and the light mode. The accent is `#3b82f6`, or `#2563eb` in the light mode. In the dark mode, the tracks, the fields
  and the resting buttons are navy, not gray. Before, the shell mixed these roles from a few colors of its own.
- phosphor-theme: only the wallpaper palette follows the wallpaper. With each other palette, a translucent surface keeps
  its color over any wallpaper, at the opacity of the design: 0.93 in the dark mode, 0.99 in the light mode. It is more
  opaque only when the text needs that.
  `ShellPalette::followsWallpaper()` tells which palettes follow.
- phosphor-theme: `Appearance.spectrum` is the spectrum of the design, for an edge and the visualizer.
  `Appearance.stops` are the colors of a mark. The two differ only in the light mode of the default palette.
- phosphor-shell-bar: the chips are as the design draws them. Text that a picture can replace is in the tooltip and
  the accessible name.
  - The workspaces are dots. A dot tells its number, the name that the user gave, the layout mode, and that a window
    needs attention.
  - The window map is one small picture. It has the windows that float too, inside the outline of
    the screen, and an empty workspace is the outline alone. Drag a window or a column in the pane of the map, which
    a click opens.
  - The clock shows the time only. The media chip has the artwork and the visualizer of the design.
    The system chip has one icon and one value for each metric. The tray is one chip, and no app shows no chip.
  - The status icons are one chip that opens the quick settings. A press of the right button on an icon opens its page.
  - The three parts of the bar keep 12 px between them. The clock moves to the right before the dots of the workspaces
    are cut. The chip of the focused app goes away before a dot is cut, and the bell, the status
    and the power chip go behind the More chip last.
  - The system chip has the name System numbers.
  - The chip of the compositor has a chip for each active tag and a count of the tab groups and of the portals. With
    none of them, it does not show. The layout mode is in its tooltip by name, such as Tiling.
- phosphor-theme: `barHeight` is 44, and 36 when compact. New defaults: `barInset` 12, `statsStyle` `numbers`,
  `statsMetrics` with the processor only, and `statusBatteryPercent` and `trayAttention` off. An app that needs
  attention then puts a mark on the tray chip. A saved setting keeps its value.
- phosphor-theme: the setting `visualizer` is `bars` by default.
- phosphor-theme: new defaults of the status icons, as in the design. The order is Do not disturb, Wi-Fi, Sound,
  Battery, Bluetooth, Microphone, Power profile, Night light and Airplane mode. Bluetooth shows when a device is
  connected, and the power profile when it is not Balanced. A saved order or choice stays, also in a file from a shell
  with more or fewer icons.
- phosphor-shell-bar: Do not disturb has a crossed bell in the status icons. With the setting "When on", the icon shows
  only in a bar with no bell, or with no room for the bell. With no room, its icon takes the place of another one, so
  the chip keeps its width. `BarHost` tells the place of the bell in `ControlCenterButton.bell` and
  `StatusIconsPanel.bell`, and the preview of the settings shows the same icons.
- phosphor-shell-bar: the page of the status icons has the lines and the distances of the design. The icon of Night
  light is a bulb, as in the quick settings.
- phosphor-shell-dashboard: a search for a shortcut with no match has no button "Clear search". The button in the
  search field and Escape remove the text.
- **Breaking:** phosphor-shell-control-center: quick settings has eight tiles, two sliders, the media player and one row
  for the battery and Appearance, built on Phosphor.Design. A state is a color, and its text is in the tooltip and for a
  screen reader. A page opens in the same panel at the same width. The host sets `batteryCharging`, `batteryTime` and
  `powerProfile`, and answers `darkModeToggled` and `airplaneToggled`. `openPanel()` takes only the page. The properties
  `spectrum`, `powerSummary` and `notificationSummary` are gone. `iconName` of `Tile` and `SliderTile` takes a name of
  Phosphor.Design. `pending` of `Tile`, and `muted`, `hasIconAction` and `iconActivated` of `SliderTile`, are gone.
- **Breaking:** phosphor-shell-bar: the pages of quick settings are a header and plain rows. The password of a network,
  the pairing code of a device and the details of a connection open in their row, and the other rows stay.
  `footerText` and `footerIcon` of `QuickDetailFrame` are gone.
- **Breaking:** phosphor-shell-bar: `StatsPanel` has one row for each resource, and a press opens its details in the
  row. A resource that the computer does not report has no row. `panelWidth` is gone. The history, its range, the swap,
  the drives and the pause of the readings are in the open row.
  The memory has a meter for itself and one for the swap, and no history.
- phosphor-shell-bar: the icon in the volume slider of the sound page is the mute button, and there is no second icon.
- **Breaking:** phosphor-shell-bar: `TrayPanel` has only the grid of the apps. A press on an app opens its menu as a page
  of the same panel, and a submenu is the next page. The header of the menu opens the app, and the menu ends with the
  switch that puts the app in the bar. `popoutBlurRect` and `popoutSecondaryBlurRect` of the panel are gone.
- phosphor-shell-bar: `StatusIconsPanel` and the settings of the status icons, the tray and the system numbers are built on
  Phosphor.Design, with short names in place of sentences.
- The notification center, the launcher, the list of shortcuts, the calendar, the lock screen and the authentication
  dialog have the look of Phosphor.Design. Titles, hints and sentences that report nothing are gone from the screen.
  An empty state is one dim icon with its text as the accessible name. An error keeps its text.
- phosphor-shell-launcher: a result is one line with its kind at the end. `LauncherModel::setPinnedApps()` gives the
  start page the pinned apps first and then the windows, and `AppsProvider::setPinnedIds()` keeps a pinned app in the
  list past the maximum. The height of the launcher follows its rows, up to six.
  The filters are one segmented row, with Apps before Windows, and a button clears the text.
- phosphor-shell-bar: `OsdDrawerPanel` shows on and off with the color of the icon. A power profile has no second line,
  and a track has no chip. `ToastDrawerCard` shows more of the text of a
  notification that has buttons, up to 280 characters.
- phosphor-shell-notifications: the height of `NotificationCenter` follows its content, up to `maximumHeight`.
- phosphor-shell-polkit: `PolkitPrompt` is 380 px wide. The command is behind the details button. The dialog has no empty
  line, a request that takes no answer has one line in place of the field, and a correct password shows only a check.
- phosphor-theme: `lockLayout` is `centered` by default.
- phosphor-shell-lock, phosphor-shell-polkit: the lock screen and the authentication dialog show the short code of the
  keyboard layout, such as US. The dialog shows it only when the user has more than one layout.
- phosphor-shell-dashboard: `Cheatsheet` has the size and the one column of Phosphor.Design, and it is as high as its
  content. The search looks in all the modes, and a mode ends the search. "Assigned only" is below the modes. The close
  button is gone, because Escape and a press beside the sheet close it.
- phosphor-shell-dashboard: the search field of `Cheatsheet` has the focus color, and each mode has its own icon.
- phosphor-shell-notifications: the cards of an open stack are closer together than two stacks, and a picture does not
  make a card higher.
- phosphor-shell-notifications: the icon of a notification has the tone of its app, such as purple for a chat app. The
  list and the page of the rules take it from `NotificationRulesModel::toneFor()`, which follows the kind of the app.
- **Breaking:** phosphor-shell-notifications: `NotificationRulesModel::addRule()` takes no tone, and the file of the
  rules keeps none. A tone in an older file has no effect.
- phosphor-shell-notifications: the time of a card is short, such as 2m, 1h and 3d. The date and the time are in the
  tooltip and in the accessible description.
- phosphor-shell-notifications: in the list, a closed critical card has one line of text, as each other card. A press
  opens it to the full text and the buttons. The popup still shows more.
- phosphor-shell-power: with the new property `PowerMenu.keyboard` set to false, no row is lit when a pointer opens the
  menu. The first arrow key, Enter or Space then shows the selected row and runs nothing.
  `PowerButton.pointerPress` tells the host that a pointer pressed the chip, or its row in the overflow menu of the bar.
- phosphor-shell-bar: the overflow menu of a bar opens the widget of its own screen, and not the one of the first screen.
  A key in that menu opens the panel of the tray with the focus ring.
- phosphor-shell-power: a held Space is one press, so it no longer arms and runs an action such as Restart. Tab moves the
  selection, and a menu that loses the keyboard does not keep an armed row.
- `phosphor-authentication-preview` has the option `--appearance`, which shows the dialog with the colors of an
  appearance file.
- **Breaking:** phosphor-shell-lock: `LockScreen.spectrum` is gone, because the lock screen has no visualizer.
- **Breaking:** phosphor-shell-dashboard: `Cheatsheet.workspaceName` is gone, because the card that showed it is gone.
- phosphor-shell-bar: `MediaPanel` has one row for each player, the position and the visualizer, with the parts of
  Phosphor.Design. A click on the visualizer changes its style.
- **Breaking:** phosphor-shell-notifications: the cards of one app are a stack with a count, and a press opens it. A
  backend of `NotificationCenter` gives the first card `groupKey` and `groupIds`, and no rows of the kinds `group` and
  `earlier`. `clearGroup()` gets the ids of the cards. A closed card has one line of text and a small picture.
- phosphor-shell-picker: `AppearanceLibrary::chooseWallpaper()` returns `bool`. Callers that ignore the result need
  no change.
- phosphor-service-nightlight: `WaylandGammaBackend` binds `wl_output` up to v4, handles `name`, `description`, and
  `done` events, and sends `wl_output_release` on v3+ teardown with v1/v2 `wl_output_destroy` fallback.
  ([workspace#170](https://github.com/phosphorworks/workspace/issues/170))
- phosphor-shell: `PopupWindow` upgrades its `xdg_wm_base` binding target from v6 to v7, clamped to Qt's compiled
  interface version for compatibility with older Qt Wayland builds.
  ([workspace#170](https://github.com/phosphorworks/workspace/issues/170))
- **Breaking:** phosphor-service-sni: `SniItemHot` adds `windowId`, and activation slots add a default `QWindow*`
  parameter. Consumers that link `PhosphorServiceSni` must rebuild.
- phosphor-shell-bar: tray item clicks pass the source `QWindow` to `StatusNotifierItem` for `xdg-activation-v1`.
- phosphor-theme: the focus choice `accentIndex` is now `focusStop`, with -1 (follow the theme) as the default. The
  accent is the primary role of the palette. A settings file, a preset or a saved look with `accentIndex` upgrades
  when it loads, and the old default keeps its look.
- phosphor-theme: `ShellPalette` is a view of the roles, with the grounds that Phosphor.Design gives them. In the
  light mode a card is lighter than its window. In the dark mode each ground reads the role one step lighter than its
  name: the surface is `surface_container_high`, the card `surface_container_highest` and the recess
  `surface_container_low`. The built-in palettes and the roles that a library palette leaves out move with them, so
  that their colors stay the same.
- **Breaking:** phosphor-theme: the light grounds also read one role higher. The window is `surface_container`, the
  sidebar `surface_container_high`, the card `surface` and the field `surface_container_highest`. The desktop stays
  `surface_dim`. Phosphor.Design's Theme shows the track as `surface_variant`, or as `surface_dim` when
  `surface_variant` is almost the field. The built-in light palettes move their colors to these roles, so that each
  ground keeps its color. A library palette has a format: the new setting `libraryPaletteFormat` is 2. A settings file,
  a preset or a saved look can hold a palette of format 1 (no key). It moves its light grounds and their text roles when
  it loads. A palette file without `"format": 2` moves them when the picker reads it, so a palette file of another
  program must add `"format": 2`. `RetintController` writes `"format": 2`. `phosphor-theme-cli` writes it for the roles
  of matugen and the built-in palette, and a copy of a palette file keeps the tokens and the format of the file. In a
  palette of format 2 the light `surface` is the card. An earlier version reports `libraryPaletteFormat` as not known,
  keeps a copy of the file at the next change and drops the key. The palette then moves again at the next load of this
  version. `PaletteStore` reads the roles of matugen without a format.
- phosphor-theme: a light library palette with few colors gets a desktop and a track darker than its field
  (`surface_dim` and `surface_variant` are 14% and 20% toward the text). Before, the desktop was lighter than the
  window.
- phosphor-theme: the brand fallbacks of `Appearance.qml` for the light danger, success and warning are the new values
  of the light Phosphor palette.
- phosphor-shell-control-center: the quick settings (focus, night light and the others) stand on the card, as the
  tiles do. Before, they were on the recess, darker than the drawer.
- **Breaking:** phosphor-shell-control-center: the button at the bottom right of the quick settings is "Settings" and not
  "Appearance". It sends `settingsRequested()` and no longer `panelRequested("appearance")`, so a host must open its
  settings app there. A computer with no battery has the same button, in the same place. (phosphorworks/workspace#28)
- phosphor-shell-picker: `RetintController` no longer strips the brand stops. A palette without stops gets the
  stops of its own roles.
- The surfaces show errors, attention, caps lock and battery states in `Appearance.danger`, `warning` and
  `success`, not in a stop of the spectrum or a fixed color.
- phosphor-theme: a bad or unknown value in the settings file is reset or dropped, and the other values stay. The
  first write after such a load keeps the original file as `appearance.json.<UTC time>-<NNN>.bak`, and the last
  three of these copies stay. Other `.bak` files stay. `notice` names the settings and the copy. It clears at the
  apply after the one that names the copy. When the copy fails, the save goes on and the notice says so. The file
  keeps the original values until a save replaces it, and the next change tries the copy again. matugen's own
  spelling of a scheme type, such as `scheme-tonal-spot`, counts.
- phosphor-theme: a file that cannot be opened or read as a settings document is not overwritten, and a preview does
  not start on it. When the user fixes it, the next change reads the fixed file first and builds on its values.
  `setValues()` refuses the call that reads the file again when the file has other values, because its map came
  from the values before the read.
- phosphor-theme: the mode of a library palette is the WCAG luminance of its ground (0.5 or more is light), as for
  Phosphor.Design. It was a luminance of the sRGB values over 0.5, so a mid-gray ground such as `#a0a0a0` is dark
  now. `Theme.isDark` follows the same mode.
- phosphor-shell-picker: one bad saved look, or one bad value of a look, costs only that, and the first write keeps
  a copy of `presets.json`. A file of looks that cannot be read is not overwritten, and a folder at its path is not a
  file of looks. An import names the setting of its first bad value and checks only the values that a look applies.
- phosphor-shell-widgets: the focused window of a placement map shows the text role, not the focus role: a window
  hue can be the focus color. The cursor of the arrow keys is keyboard focus. On a placement map it is 2 px of the
  ground (`PlacementMiniature.ground`) and then 2 px of the focus inside the cell. On a window map it is the ring
  outside the card (`WindowMapCard.cursor`). `WindowMapCard.ringRoom` insets the card in its list cell, so a list
  that clips shows the whole ring. A selection that is not the cursor takes the text role, except on a card in a row. An
  urgent cell pulses in `Appearance.danger` after 1 px of the ground, because a hue can be the danger color.
- phosphor-shell-lock: the password field shows the accent while a check runs without keyboard focus. The focus color
  shows only keyboard focus.
- phosphor-shell-picker: a cache that the app writes in the background no longer ends a wallpaper choice or an
  import in flight. A failed matugen run keeps the wallpaper palette of another wallpaper, and the custom colors of
  a user's matugen config are left out of the roles. A matugen result that the store cannot write, for example on
  a full disk, runs again on the next change.
- phosphor-shell-launcher: `tools/generate_emoji_data.py` requires an explicit `--input` path instead of assuming a
  Plasma emoji dictionary path.
- examples: `phosphor-popout-demo` uses `PushButton` of `Phosphor.Design` and `ThemeSync` from `Phosphor.Widgets` and
  removes its local `PhosphorButton.qml` copy.
- examples: `phosphor-widgets-kitchen-sink` showcases the active `Phosphor.Widgets` components with live polarity,
  palette, and focus controls.

### Removed

- **Breaking:** phosphor-shell-dashboard: `StageOverview` and its parts. The overview is a part of the compositor. The
  module keeps `Cheatsheet`.
- **Breaking:** phosphor-shell: `PlacementMap::occupancyForScreen()` and `occupantsForScreen()`, `PlacementMapParser::modeForScreen()`,
  `parseCurrentTiles()` and `parseVisibleStrip()`, and the methods of `PlacementMapScreen` that only the map calls. The
  labels of the host have no icon, so an icon comes only from the shell.
- **Breaking:** phosphor-shell-widgets: the property `showLens` of `PlacementMiniature`, and the frame that it showed on
  a strip. The cells are parts of the screen and the frame was a part of the strip, so it covered the wrong area. The
  cells are only the visible columns, and no frame is necessary. `PlacementMapScreen::lens` stays.
- **Breaking:** phosphor-shell-dashboard: the section "All shortcuts" of `Cheatsheet` and the scope `all` of
  `ShortcutReferenceModel`. Each shortcut is in one of the other sections, and the search still looks in all of them.
- **Breaking:** phosphor-shell-notifications: the buttons of `NotificationCenter` for do not disturb, for the unread
  notifications and for "mark all as read", the property `unreadOnly`, the headings, and the unread mark of a card. The
  design has no read state in the list. The visible list calls `markAllRead()` of the backend, and a backend gives no
  rows of the kind `section`. Quick settings has do not disturb.
- **Breaking:** phosphor-shell-widgets: `ShellButton` and `ShellComboBox`. Use `PushButton`, `IconButton` or `ListRow`
  of `Phosphor.Design`, and `ComboBox` of `Phosphor.Style`. The window map, the overview, the shortcuts, the settings
  of the tray and the status icons, the Bluetooth panel, the numbers of the system and the authentication dialog use
  them.
- **Breaking:** phosphor-shell-widgets: `MediaCard`. Only an example and a storybook page used it. The media panel of
  the bar shows the player.
- **Breaking:** phosphor-shell-launcher: the filter "Actions" of `Launcher` and the filter `actions` of `LauncherModel`.
  The user finds an action by its name, and each action has its own place in the shell.
- **Breaking:** the library phosphor-shell-osd, with `OSDHost`, `OSDCard`, `VolumeOSD`, `BrightnessOSD`,
  `MicOSD` and `CapsLockOSD`. Use `OsdDrawerPanel` of phosphor-shell-bar, in the drawer of the bar.
- **Breaking:** phosphor-shell-notifications: `Toast`, `ToastHost` and `NotificationCard.arrival`. Use
  `ToastDrawerCard` of phosphor-shell-bar, in the drawer of the bar. `NotificationRulesModel.evaluate()` gives the rule
  of a notification.
- **Breaking:** phosphor-shell-widgets: the QML component `PhosphorButton`. Use `PushButton` of Phosphor.Design.
- **Breaking:** phosphor-theme: `Tokens.elevation_0` to `Tokens.elevation_5` and `Tokens.radius_tile`. Nothing used them.
- **Breaking:** phosphor-shell-widgets: `ShellSurface.accented` and `ShellSurface.barSurface`, and the light at the top
  of the surface. The design has one flat color for each panel, and the spectrum only on the edge of the shell body. The
  shortcut list, the overview and the Appearance window show it.
- **Breaking:** phosphor-shell-widgets: the unused QML components `PhosphorSlider`, `PhosphorTextField` and
  `PhosphorCard`. Use `BigSlider`, `InputField` and `Surface` of Phosphor.Design. For the ground of a shell surface, use
  `ShellSurface`.
- **Breaking:** phosphor-shell-bar: the unused QML components `BarIconButton`, `StatusIcon` and `TrayButton`. Use
  `BarChip` of Phosphor.Design for a chip of the bar and `Icon` of Phosphor.Design for a glyph of the design. Use
  `ShellIcon` of Phosphor.Widgets for an icon of the icon theme, and `PushButton` of Phosphor.Design for a flat button.
- **Breaking:** phosphor-popout: the unused QML component `PaneHost`, the root item of a pane that a placement engine
  puts on the desktop. Use `PopoutHost`.
- **Breaking:** phosphor-shell-dashboard: the unused script `ChordLayout.js`. `Cheatsheet` shows the shortcuts in
  groups, and `ShortcutReferenceModel` sorts and filters them.
- **Breaking:** phosphor-theme: the unused class `AppearanceWatcher`. `AppearanceStore::effectiveValues()` reads the
  saved appearance or its live preview from a file. It reads once, so the caller watches the file.
- phosphor-shell-widgets: the unused picture `phosphor-mark-512.png`. `PhosphorMark` draws the mark from its SVG files.
- **Breaking:** phosphor-theme: `Tokens.font_weight_regular` and `Tokens.font_weight_bold`. The type scale has only the
  weights 500 and 600. Use `Tokens.font_weight_medium` and `Tokens.font_weight_demibold`.
- **Breaking:** phosphor-theme: `FontFaces`. `Metrics` of `Phosphor.Design` chooses the fonts, and
  `<PhosphorDesign/Fonts.h>` gives the same choice to C++ code.
- **Breaking:** phosphor-theme, phosphor-shell-bar: the setting `presentation` and `Appearance.stage`. The design has one
  overview, and a click on the map of the windows opens its pane.
- phosphor-shell-picker: the type `LookScene`, and the descriptions of the wallpapers and the presets.
- **Breaking:** phosphor-theme, phosphor-shell-picker: the settings `surfaceEffect`, `surfacePacks` and `desktopStyle`, their
  controls on the Style page and `Appearance.surfacePacks`. They had no effect. A settings file, a saved look or a
  preset that has them still loads, without a message.
- **Breaking:** phosphor-shell-bar: the QML components `DetailCard`, `DetailDeviceRow`, `DetailEmptyState`, `DetailList`,
  `DetailNotice`, `DetailSectionHeading`, `DetailVolume`, `StatsCard`, `StatsDrives`, `StatsFacts`, `StatsHistory`,
  `StatsMemoryMeter`, `StatsOverview`, `StatusMenuItem` and `TrayDrawer`, and `StatsModel.icon()` and
  `StatsModel.sensor()`. `PanelRow`, `PanelCard`, `PanelScroll`, `PanelVolume` and `ArrangeRow` replace the components.
- **Breaking:** phosphor-shell-bar: unused pre-redesign QML components `PanelRow`, `PanelToggle`, `ValueRow`, and
  `PaneTether`.
- **Breaking:** phosphor-shell-dashboard: unused pre-redesign QML component `ChordPill`.
- **Breaking:** phosphor-shell: `WallpaperService` no longer seeds its store from another desktop through
  `PhosphorShaders::IWallpaperProvider` and drops its `PhosphorShaders` dependency.
- **Breaking:** phosphor-shell-picker: `WallpaperCandidates` scans plain image files only and removes Plasma wallpaper
  package scanning (`packageImage()` and `packageName()`).
- phosphor-shell-widgets: `XdgIconLookup` no longer hardcodes `breeze` or `breeze-dark` in its fallback icon theme
  chain.

### Fixed

- phosphor-shell: `PerScreen` makes no delegate for a monitor that is gone. (phosphorworks/workspace#504)
- phosphor-shell-desktop: `DesktopIcons` no longer writes a script error when its monitor goes away.
  (phosphorworks/workspace#499)
- phosphor-shell-launcher: a copied picture shows as "Image" with its size, and other data as "Copied data". Before, the
  row showed the identifier of the type. The `history` of `ClipboardService` has the role `size` for it. The member
  layout of `ClipboardProvider` changed, so the ABI breaks. Rebuild code that uses it. (phosphorworks/workspace#502)
- phosphor-shell-desktop, phosphor-service-files: `OpenWithDialog` names a link in plain words, such as "Always use this
  app for web pages". `typeText` is empty for a type that has no name in the MIME database, and no longer its
  identifier. (phosphorworks/workspace#495)
- phosphor-shell: `ScreenModel` no longer reads the screen of a primary monitor that went away, and
  `PerScreenPanels` makes no panel for such a row. (phosphorworks/workspace#486)
- phosphor-shell-launcher: `AppsProvider::entriesChanged()` also comes when only the command of an app changed.
  (phosphorworks/workspace#457)
- phosphor-shell-bar: `NetworkPanel.openLocation` opens the page where the user signs in to a network, as
  `DockHost.openLocation` opens a place. A shell can give a function that does not hold the interface.
  (phosphorworks/workspace#424)
- phosphor-shell-desktop: a card tells when a web page did not open, and when no web browser is installed.
  (phosphorworks/workspace#424)
- phosphor-shell-bar: the heading of the calendar has the year before the month where the long date of the language does,
  such as in Japanese. ([workspace#373](https://github.com/phosphorworks/workspace/issues/373))
- phosphor-shell-bar: the calendar names the month and the days in the language of the locale. Before, the heading and
  the names for a screen reader were always in English.
  ([workspace#358](https://github.com/phosphorworks/workspace/issues/358))
- phosphor-shell-bar: the clock names the right date in its tooltip and for a screen reader in a time zone west of UTC.
  Before, it named the day before. ([workspace#357](https://github.com/phosphorworks/workspace/issues/357))
- Each library sets `QT_USE_QSTRINGBUILDER` for its own sources. Before, `phosphor-shell-widgets` did not compile in a
  program without it. ([workspace#345](https://github.com/phosphorworks/workspace/issues/345))
- phosphor-service-sni: a tray app that starts after the host took over `org.kde.StatusNotifierWatcher` from a different
  shell shows its item. The host did not register with its own watcher then. Thus the watcher told that there is no
  host, and some apps, such as Chromium, waited for one.
- phosphor-shell-notifications: a new notification no longer takes away a reply that the user writes in
  `NotificationCenter`. While the field of a reply is open, its card keeps its place and the new cards come below it.
  The text also stays when the field closes, when the stack closes, and when the list scrolls far away.
- phosphor-service-clipboard: the clipboard history no longer stops when a program does not finish the data that it
  copied. After the next copy, the history waits 5 s, cancels that read, and goes on with the newest copy.
- phosphor-service-polkit: a `polkitd` that does not answer no longer stops the program. Before, the registration of
  the agent held the start for up to 50 s, and a restart of `polkitd` and the end of the agent could wait too.
- phosphor-service-polkit: a registration that timed out no longer blocks each later one. `polkitd` could accept it late,
  for an agent that was not there any more.
- phosphor-shell-bar: the first Tab in an open panel of the bar goes to the first control of the panel. Before, it went
  to the first control of the bar when the panel itself had the focus, as in the quick settings, the notifications, the
  calendar and the media panel. The focus at the opening does not change, so a screen reader still says the name of the
  panel, and no control has a focus ring before the first Tab.
- phosphor-shell-notifications: the notification center no longer takes the keyboard focus from a card when a different
  notification comes or goes, or at the Up and Down keys. When the card with the focus goes away, the card that now
  shows its message gets the focus on the same button, then the next card, then the last one. When that card does not
  have the button, or the user wrote a reply, the center has the focus.
- phosphor-service-sni: a tray app that does not answer no longer stops the shell. `StatusNotifierItem` read about 18
  properties one after the other, and waited up to 2 seconds for each. `DBusMenuModel` waited up to 25 seconds for the
  icon folders of a menu. Both now read without a wait. An item shows when its app gives the first answer, with all of
  its values, and `isValid` is false until then. An app that answers late gets its item late, at the place of its
  registration, and a late answer of an item that went away does nothing. A read that gets no answer comes again.
- phosphor-shell-bar, phosphor-shell-launcher, phosphor-shell-notifications: a new title, count or state in a list no
  longer takes the keyboard focus from its row. This applies to the status icons and their settings, the sound outputs
  and power profiles, the tray, the windows and actions of an app, the hidden apps, the layouts of the window map, the
  pinned apps, the actions of a notification, and the notification rules. When the row goes away, the next one gets the
  focus.
- phosphor-shell-picker, phosphor-shell-lock: the same correction for the lists of the Appearance pages and the power
  menu of the lock screen. The lists are the palettes, the looks, the screens, the buttons beside the
  widgets of the bar and the apps of the tray.
- phosphor-shell-picker: a control that goes away or turns off gives the focus and its ring to the one beside it. This
  is so for a look that the user deletes or applies in the dialog, for the map of the screens when one screen is left,
  and for the last widget of a part of the bar.
- phosphor-shell-widgets: when the row with the focus ring goes away from a `KeyedRepeater`, the next row shows the
  ring. Before, it got the focus with no ring. A row that goes away while its window is not active, or below a dialog,
  also gives its focus to the next one.
- phosphor-service-upower: `UPowerHost` is `available` only after it has the first values of the display device. Before,
  a battery that is there was not present for a moment at each start of UPower. When that first reading fails, the host
  is not available and tells the error.
- phosphor-shell-desktop: when the file of an open rename field goes away, the next keys no longer reach the icons or
  the app. Before, a Return opened the icon beside it. The icons take keys again after a pause of a double click, a
  click, a new focus, or when the ring is on the renamed icon. A desktop with a problem of the folder is no Tab stop any
  more after the icons had the focus. (phosphorworks/workspace#287)
- phosphor-service-files, phosphor-shell-desktop: a desktop icon shows the preview of a picture whose file was away for
  a moment while it loaded. Before, the icon kept the symbol of a picture file. When the content of a picture changes,
  the old preview stays until the new one is there. It also stays when a rename is undone while the picture loads.
  `DesktopFolderModel` has the new role `changed`, and a source of `DesktopIcons` must have it.
  (phosphorworks/workspace#287, phosphorworks/workspace#387)
- phosphor-shell-widgets: a `ShellSurface` that goes away takes the item of its shadow with it. Before, each surface left
  one behind.
- phosphor-shell-widgets: a `ShellIcon` that changes or goes while its drawing loads no longer leaves the picture
  behind. The drawing loads at once now. `SvgImages.url(svg)` does the same for an `Image` with another SVG text.
- phosphor-service-polkit: a request for a password does not leak the names of the identities.
- phosphor-theme: `MatugenRunner` deletes its process when the process ends, and not 5 s later.
- phosphor-shell-launcher, phosphor-service-files, phosphor-shell-bar, phosphor-shell-desktop,
  phosphor-shell-filepicker, phosphor-shell-picker: names of apps, files, Bluetooth devices, wallpapers and palettes
  have the order that a person expects, also with no locale (`LC_ALL=C`). Before, the launcher, the other apps for a
  file and the Bluetooth page then showed each capital letter before each small one. The file picker, the wallpapers and
  the palettes showed a letter with an accent after z in each locale. 2 comes before 10 now in all of these lists.
  The pictures that the user added are in the order of the names on the screen, and not of the hash in the file name.
- phosphor-service-files: `DesktopFolderModel` uses the shared order of names. With `sortReversed`, names that differ only
  in zeros before a number, such as "file 1" and "file 01", are reversed too.
- phosphor-shell-bar: the outputs, the inputs and the apps of the Sound page are in the order of their names. Before,
  they were in the order of the sound service, for example "Output 10" before "Output 2". Two streams of one app keep the
  order of the service, so that a new track moves no row. The adapters of the Bluetooth page, the devices of the
  Battery page and the Wi-Fi networks of one strength are in the order of their names too.
- phosphor-shell-notifications: the "Reply" button of a notification gives the reply field the focus of the keyboard with
  each key that presses the button, so the list keeps the field in view. Before, it looked for a key that Phosphor.Design
  hides when Return presses a button.
- phosphor-shell-bar: a row of the Bluetooth page or of the Wi-Fi page keeps the focus of the keyboard when a scan
  changes the list. Before, each change made all rows again. When the row with the focus goes away, the row at its place
  gets the focus, or the row of the connected network when the computer joined it. When a network or a device goes away
  while the user writes its password or its code, the keys press no other row.
- phosphor-shell-widgets: `ThemeIcon` no longer draws a black ground behind an SVG icon that has a `<clipPath>` outside
  `<defs>`, such as the trash, the printer and the headphones of Adwaita. Qt draws the shapes of such a clip path as a
  part of the picture. Qt still does not cut a picture along its clip path. A compressed icon (`.svgz`) and an icon
  with a picture in a file of its own do not have the correction.
- phosphor-shell-bar: the paired devices of the Bluetooth page are in the order of their names, the connected ones first.
  Before, three or more of them could be in any order.
- phosphor-shell-launcher: an app gets the values of `%c`, `%i` and `%k`, and only a space divides the arguments of a
  valid `Exec` line. `xterm` and other terminals that start the exact words get the absolute path of a program that is
  in `PATH`. An app no longer gets the activation token or the sockets of the service manager that belong to the shell.
  A line that breaks the specification still starts, and the log names the fault. A line of Wine with a space or
  parentheses in a path now starts with the right path. The launcher does not list an app with no `Exec` and no valid
  D-Bus name, because nothing can start it. (phosphorworks/workspace#287)
- phosphor-theme, phosphor-popout: a program built with asan no longer stops at its start with an ODR violation when it
  links `Phosphor.Theme` or `Phosphor.Popout`. The library alone has the generated code of its types now.
  `PopoutController.h` and `PopoutRequest.h` no longer include `<QtQmlIntegration/qqmlintegration.h>`.
- phosphor-shell: `PopupWindow.popupVisible` is false after the compositor or Qt closed the popup, or after the window
  of its anchor went away. Before, it stayed true, and the popup did not open again. A popup follows its anchor item,
  and several changes move it once. The item in a popup gets the keys while the window of the anchor has the keyboard.
- phosphor-shell-notifications: the message about more than 256 rules ends with "Leaving out the rest." The message about
  an app with more than one rule ends after its reason. Before, both told that the current value stays or that the
  default counts.
- phosphor-shell: `PlacementMap` shows no window that waits for a monitor that is off (`waiting` in
  `placement.windows()`), and none with a state that it does not know. Before, such a window was on the map and made its
  desktop occupied. When the monitor is on again, the same window is on top in each zone.
- phosphor-shell-notifications: the message about a rule with no app tells that the rule is left out. Before, it told that
  the current value stays. With several mistakes, "Keeping the current value" is at the end only when a value stays, and
  the message names that value. A wrong value in a new rule gives "Using the default."
- phosphor-shell: the placement map also uses an answer that the host gives after more than 5 seconds. Before, it
  dropped the answer. It then showed no windows until the next connection to the host. (phosphorworks/workspace#200)
- phosphor-shell-launcher, phosphor-shell-picker: a right-click in the search of the launcher and in the path of the
  palette folder opens the text menu of the design. Before, it opened no menu.
- phosphor-shell-bar: an open menu of a text field closes at once when its drawer starts to close. Before, it stayed until
  the drawer was closed.
- phosphor-shell-dashboard, phosphor-shell-picker: marked text in the search of the shortcut sheet and in the path of the
  palette folder has the same colors as in the other fields.
- phosphor-shell-dashboard, phosphor-shell-polkit: a right-click in the search of the shortcut sheet and in the password
  field of the authentication dialog opens the text menu of the design. Before, it opened the menu of Qt.
- phosphor-shell-polkit, phosphor-shell-bar: Undo no longer brings a password back after the authentication dialog or the
  Wi-Fi page cleared its field, or the code of a Bluetooth device. Before, the button that shows the password could then
  show it.
- phosphor-shell-bar: the code that the user types for a Bluetooth device no longer goes to the accessibility bus in plain
  text when the page changes.
- phosphor-shell-bar: the Return key no longer accepts the pairing of a Bluetooth device from the hidden field of its PIN.
  Before, a key that stayed down after the PIN also answered the next question of the device.
- phosphor-shell-bar: when all Bluetooth adapters are off and one comes on, the Bluetooth page goes to it, unless the
  user chose another one.
- phosphor-shell-notifications: a save of `NotificationRulesModel` does not write over an empty file. It is refused like
  one over any other file with a mistake. (phosphorworks/workspace#251)
- phosphor-shell-bar: the buttons in `ToastDrawerCard` have the distances of the design. They were 2 px too far below
  the text, and 6 px too near to the line of the time. They are now in the card, so a press beside them opens the
  notification center, as each press on the card does. (phosphorworks/workspace#251)
- phosphor-shell-bar: the arrow keys and Enter work in the menu of a tray app that opens directly, for example from the
  bar or from a command. The first entry got no focus when the app sent its menu before the drawer opened. The page of
  a status icon had the same fault. (phosphorworks/workspace#207)
- phosphor-shell-bar: a right click on the layout chip gives the focus to the menu of the window map. It stayed in the
  bar when no other panel was open. (phosphorworks/workspace#207)
- phosphor-service-sni, phosphor-shell-bar: an entry in the menu of a tray app can bring a window of the app to the
  front. `StatusNotifierItem::clickMenuEntry()` gives the app an activation token before the click. Before, a window that
  was open behind another one only asked for attention. (phosphorworks/workspace#207)
- phosphor-shell-bar: a request for the menu of a tray app shows it also while the panel is open on its settings. A host
  that keeps the panel changes `TrayPanel.openRevision` for each request. (phosphorworks/workspace#207)
- phosphor-shell-picker: a save of a look does not lose an edit of `presets.json` that the user made while the program
  runs. When the edit has a mistake, the save fails and the file stays. An export has the edited look.
  (phosphorworks/workspace#251)
- phosphor-shell-notifications: after a failed save of the notification rules, the next call tries the save again, also
  when it changes nothing. Before, a removed rule could come back at the next start. (phosphorworks/workspace#207)
- phosphor-shell-notifications: a change of the notification rules keeps what the user edited in the rules file, and does
  not replace a file that has a mistake. Before, these rules were lost. (phosphorworks/workspace#207)
- phosphor-shell-bar: the message of a panel follows the text size of the shell. Before, it kept the normal size.
- phosphor-shell-widgets: a tab group keeps its place in `WorkspaceNavigator` when only `minimized` tells that its
  active tab is minimized. Before, the group was not in the picture.
- phosphor-shell-bar: `OsdDrawerPanel` tells a screen reader which level the number belongs to, and that a sound is off.
- phosphor-service-pipewire: `PwNode::setVolumeLevel()` keeps the balance of the channels, also from and to 0. Before, each
  change of the volume set all channels to one value. `volumeLevel` is now the level of the loudest channel. Before, it
  was the first one, so a device with only its right channel on had the volume 0. (phosphorworks/workspace#205)
- phosphor-service-mpris: `MprisPlayer::volume` gets the value of the player again when the player refuses a write. Before,
  it kept the refused value. (phosphorworks/workspace#205)
- phosphor-shell-bar: a microphone, and a name with "update" in it, no longer show the icon of a phone.
- phosphor-service-lock: a new `LockService` takes over the session lock that the process still holds, as after a hot
  reload of a shell. The lock screen comes back and asks for the password. Before, the service started unlocked while
  the session was locked, so no lock screen showed and nobody could unlock the session. An answer of the compositor in
  the time between the two services is not lost.
- phosphor-shell-bar: with no list of workspaces, as on KWin, the map pane shows no row of workspaces. Before, the pane had
  an empty row, and the tooltip and the accessible name of the placement map told "Workspace 0".
- phosphor-shell: the map of a snapping screen shows which window has the focus. Before, it showed none, and the window
  map marked the first window. `PlacementMap::setWindowMetadataSnapshot` takes the key `focused` for this.
- phosphor-shell-widgets: the first selection of the window map goes to the focused window also when the focus comes after
  the windows. Before, a map that was open during a change of the workspace selected the first window.
- phosphor-shell: after a reload of the shell, `ToplevelListModel` announces a new title or app id also for the windows
  that were open before the reload.
- phosphor-shell-bar: a screen reader can move the position slider of `MediaPanel`. Before, the slider moved and the
  player got no call.
- phosphor-shell-bar: with many workspaces, the row of `MapPane` shows the whole focus ring of a workspace at its edge.
  Before, the edge cut the ring.
- phosphor-shell-bar: the position slider of `MediaPanel` tells a screen reader the correct time when the panel opens. It
  gives no "Binding loop" warning any more.
- phosphor-shell-bar, phosphor-shell-notifications: the switches of the detail panels show the pointer, and the switch of
  a notification rule is the `Switch` of `Phosphor.Style`.
- phosphor-shell-polkit: a disabled password field is at half opacity with its text. Before, only its ground was.
- phosphor-shell-bar, phosphor-shell-dashboard, phosphor-shell-notifications, phosphor-shell-picker,
  phosphor-shell-power: a disabled control does not show the pointer.
- phosphor-shell-picker, phosphor-shell-polkit: the accent colors and the plate of the account show the pointer.
- phosphor-shell-control-center: a `Tile` shows the pointer, except when a click on it does nothing.
- phosphor-shell-bar: the play button and the position of `MediaPanel` show the pointer.
- phosphor-shell-bar, phosphor-shell-dashboard, phosphor-shell-launcher, phosphor-shell-lock,
  phosphor-shell-notifications, phosphor-shell-widgets: the visualizer, `AppearanceButton`, the search and the filters
  of the launcher, the password field of the lock screen, a notification that opens, the workspace cards and the windows
  of a map show the pointer. The emoji and the pinned apps have the same cover, and a selected one keeps its look.
- phosphor-shell-bar: the keyboard and a screen reader can change the style of the visualizer in `MediaPanel`.
- phosphor-shell-widgets: a `WindowMapCard` in a row has the ground, the line and the corners of a card of the design.
  The selected one has an edge in the accent color.
- phosphor-shell-dashboard, phosphor-shell-polkit: the search of `Cheatsheet` and the password field show the pointer.
- phosphor-shell-bar, phosphor-shell-control-center: a slider keeps a value that goes back to the old one while an
  earlier value is on its way. Before, the service did not get the second value. A slider also goes back at once when
  the service reports that it did not take a value, and after a short time when the service gives no answer.
- phosphor-shell-bar, phosphor-shell-control-center: a new sound device or display ends a drag on its slider. Before,
  the new device got the level of the drag.
- phosphor-shell-bar, phosphor-shell-picker: a screen reader can move the volume sliders, the slider of the night light
  and the sliders of the look settings. Before, the slider moved and nothing else changed.
- phosphor-shell-dashboard: a shortcut with no placement mode, or with an unknown one, is in the section "General" of
  `Cheatsheet`. Before, only "All shortcuts" and the search could show it.
- phosphor-shell-lock: with two monitors, each `LockSurface` covers the monitor of its `screen`. A `LockSurface` that QML
  creates now shows after all its properties are set. `LockSurfaceWindow` has a new base class, so build its C++ users
  again.
- `phosphor-shell`: the map of a desktop in snapping has its windows that are in no zone. Before, it told that the
  workspace had no windows after a change from tiling to snapping. This needs a phosphor-engine-libs that gives these
  windows in `getWindowStatesForDesktop` and tells when one closes.
- `phosphor-shell`: the map of the current desktop in snapping has only the windows of this desktop. Before, it also had
  the windows in the zones of the other desktops of the screen. It now also follows a switch between two desktops that
  have the same layout.
- phosphor-shell-notifications, phosphor-shell-bar: each icon in the tile of a notification is as large as in the design.
  Before, some drawings and the icons of the icon theme were larger. `NotificationIcon` of phosphor-shell-widgets draws
  them in the notification center and in the popup.
- phosphor-shell-notifications: the text of a closed card always ends with "…" when it is longer than the card. Before,
  it could stop after a word or a line break with no sign.
- phosphor-shell-bar: `OsdDrawerPanel` shows the icon and the number of a muted volume in the muted color, as the design
  does.
- phosphor-shell-widgets: `ThemeIcon` gives an icon that leaves its text color to the desktop the color of the item.
  Breeze has such icons for the small sizes, for example `folder`. Before, they had the color of the icon theme, so a
  theme for a dark desktop gave white icons on a light surface. The window map, the launcher and the bar use this item.
- phosphor-shell-widgets: when an icon theme does not have the exact size, `ThemeIcon` takes the next larger icon, as
  `QIcon` does. Before, it took the closest size with no platform icon theme.
- phosphor-shell-bar: the tray draws an icon that leaves its color to the desktop in the color of the tray, also when
  the setting `trayIcons` is `color`. Before, such an icon was not visible on a light bar with an icon theme for a dark
  desktop. Colored icons and the images that an app sends keep their colors.
- phosphor-shell-bar: `PanelFrame` shows its scroll bar only when the content is taller than the frame.
- The shortcut list, the password dialog, the questions of the Appearance window and each modal popout have
  `Theme.shade` of Phosphor.Design behind them. Before, each one had a color of its own, and the shortcut list made the
  desktop lighter in the light mode. `PopoutHost` has the property `modal`, which a transport sets.
- The shortcut list has no drop shadow, as in the design. In the light mode, the shadow was a pale glow on a dark window.
- phosphor-shell-bar: the placement box of the window map is as wide as its text. A wide font of the user cut
  "Scrolling".
- The percentage of the battery in the bar and the text of the launcher with no open windows use the selected interface
  font. Before, they used the font of the system.
- The pictures of the Appearance window, the open picture of a notification and the live
  previews of the window map have the full corner radius with a smooth edge. Before, the mask filled
  each pixel that a corner touches, so the edge had steps and covered its border line.
- phosphor-shell-bar: `ToastDrawerCard` shows the picture of a notification, such as a screenshot, as the notification
  center does. Before, the popup showed no picture. A hidden preview also hides the picture.
- phosphor-shell-notifications: an open picture that is not as wide as the card has round corners. Before, the round
  corners were at the edge of the card, and the picture had square ones.
- The pictures of the Appearance window and the open picture of a notification show with the software renderer. Before,
  it drew none of them.
- The texts of the window map, the overview, the launcher and the older widgets have a weight of 500 or more, as the
  design says. They set no weight, so they showed at 400.
- phosphor-service-brightness: a `BrightnessHost` that goes away no longer waits for the thread that talks to the
  external monitors. A call of libddcutil can hang, and the close of the control center then stopped the shell for 15 s
  and more. All hosts of a process now share one thread, which initializes libddcutil one time. A brightness that a
  host asked for before it went away still reaches the monitor.
- phosphor-service-brightness: the second `BrightnessHost` of a process finds the external monitors. Before, its
  initialization of libddcutil failed, because the first host had done it already.
- phosphor-service-brightness: an external monitor that connects later appears without a restart, and one that is gone
  goes away with `BrightnessHost::deviceRemoved`. The worker searches again when the screens of the application change,
  and when a new host opens after a change of the outputs. A process that has no access to the I2C devices yet no longer
  starts libddcutil too early, so the monitors appear once it has the access.
- phosphor-shell: `SystemStats` waits 500 ms at most for a sample in progress when it goes away. Before, a driver that
  hung stopped the shell at its end and at each reload.
- phosphor-shell-bar: a one-color icon in the menu of a tray app has the text color, so it shows in light mode too.
- phosphor-shell-bar: a click in the tray, the status icons or the system numbers shows no focus ring. Only a key does.
- phosphor-shell-bar: the picture of the wallpaper page has round corners, and its two links are one list.
- phosphor-service-pipewire: `PwNode.volumeLevel` and `setVolumeLevel()` are the volume on the scale of `wpctl`. The
  sliders, the bar and the control center use them. They showed the linear amplitude, so 52% was 14%.
- phosphor-service-pipewire: a virtual microphone (`Audio/Source/Virtual`, for example a noise filter) is in the list
  of the inputs.
- phosphor-shell-bar: a connected device on the battery page has the icon of its kind, not a battery.
- phosphor-shell-picker: a scan of the library no longer saves its first picture as the wallpaper of a user who chose
  none. To open Appearance changed the desktop.
- phosphor-shell-bar: the bar never cuts a widget. In each region, the widgets that do not fit go behind a More chip,
  one whole widget at a time, and the menu of the chip opens them. The focused app, the workspaces and the apps shrink
  before a widget goes. Before, the left region cut a widget between two scroll arrows.
- phosphor-shell-bar: the media chip has the name Media, and its press action opens the media panel. Before, a screen
  reader started and stopped the music with it, and nothing told that there is a panel.
- phosphor-theme: the setting `barInset` moves the bar away from the edge of the screen too, and the windows, the
  toasts and the notification center follow. Before, it moved only the two ends of the bar.
- phosphor-shell-widgets: the tooltip of `WindowMapCard` shows a window title that has markup as text.
- phosphor-shell-control-center: a computer with no battery has no battery button. The host sets
  `ControlCenter.batteryAvailable` when there is one. A tile with no service is dim and shows no text for its state
  (`airplaneAvailable`, `powerAvailable`), and the Wi-Fi tile is dim on a computer with no Wi-Fi adapter.
- phosphor-shell-control-center: the scroll bar has its own room and does not cover the tiles. "Focus" is now "Do not
  disturb", as in the notifications. The second link to the power profiles at the bottom of the page is gone.
- phosphor-shell-bar: the wallpaper page shows the default picture of the shell when the user has chosen none. The
  host gives it in `WallpaperPanel.defaultImage`.
- phosphor-shell-bar: the tray settings say that the number of bar icons is a maximum and which apps fill it.
- phosphor-shell-bar: a drawer that opens at the end of the closing motion of another drawer keeps its content. It was
  empty before.
- phosphor-shell-launcher: a filter stays when its provider has no results. The home columns keep their share of the
  width, and an emoji name uses the free width of its row.
- phosphor-shell-dashboard: the shortcut list shows readable names for the media keys, such as "Volume up", and not
  their XF86 names.
- phosphor-theme: the danger, the success and the warning of the light Phosphor palette are darker tones of the brand
  hues (`#D80941`, `#027C56`, `#B15103`). Before, the danger and the success had less than 4.5:1 on the window of the
  shell (4.19:1 and 3.36:1).
- phosphor-theme: a gray wallpaper keeps gray surfaces with each scheme and tint. They were green. A neutral scheme of
  `PaletteGenerator` has a gray key color and a gray fourth stop.
- phosphor-shell-picker: a look that does not use a saved palette no longer replaces the one of the user.
- phosphor-shell: another interval of `SystemStats` no longer makes a gap in the history. Each pause makes one.
- phosphor-service-pipewire: a `PipeWireConnection` that is destroyed right after its construction ends its loop
  thread at once. Before, the destructor could wait 5 s and terminate the thread, and a `connectToDaemon()` at that
  time ran on the calling thread.
- phosphor-theme: `MatugenRunner` gives matugen a PNG copy of an image that matugen cannot read, such as an SVG. The
  copy is at most 512 px on its longer side. Before, matugen failed on seven of the eight bundled wallpapers of the
  picker, which are SVG files, so the wallpaper palette was always the ramp of the wallpaper colors.
- phosphor-shell-picker: `AppearanceLibrary::chooseWallpaper()` returns false and sets `error` at once when the path
  is not an image that the library takes. A caller such as an IPC command can answer with the error. Before, such a
  caller set only the path with `AppearanceStore::setWallpaper()`, and the colors of the old wallpaper stayed.
- phosphor-shell-picker: a change of a setting other than the wallpaper no longer ends a wallpaper choice in flight.
  Before, "set the wallpaper, then the palette" lost the wallpaper with no error. `chooseWallpaper()` saves the clean
  absolute path, so one file has one path.
- phosphor-shell-picker: a wallpaper choice and an import of images run apart. Before, a choice, or a new wallpaper of
  the user, or Revert, dropped an import in flight: the images were copied but not listed until the next rescan.
  `cancel()` ends only the wallpaper choice, and `busy` is true while either runs.
- phosphor-theme: `MatugenRunner` runs matugen with `--dry-run`, so matugen does not render the templates of the
  user's matugen config, set the wallpaper or run its hooks.
- phosphor-shell-picker: a change of the wallpaper or of the scheme setting ends the matugen run in flight, so an old
  result cannot pass as the new one, and a discarded preview runs again when it is chosen again. The library no
  longer handles a signal of the runner while it is destroyed.
- phosphor-theme: the roles of matugen count only for the wallpaper and the scheme setting that made them. A light
  mode is no longer made from dark tokens. The wallpaper palette and traits no longer make a preview dirty.
- Tests: the tests that load `Phosphor.Design` never follow the desktop shell of the machine. Some trees build without the
  test isolation of phosphor-libs. There, each test that loads `Phosphor.Design` still gets an appearance socket where
  nothing listens. The static install test gets one too.
- phosphor-shell: `ShellEngine` no longer rebuilds the QML engine when a screen changes. Each mode change, scale
  change and hotplug tore the whole shell down and built it again, which dropped every open surface and left the
  process larger each time. The engine now syncs the panels with the screens and emits `screensSynced()`: a panel
  gets the new size, margins and exclusive zone of its output, a new output gets its panels, and the panels of a
  removed output go away. `PerScreenPanels` follows its model, and `ScreenModel` reports a size change of the same
  screens as `dataChanged`. A panel that is not per-screen and loses its output still reloads the shell.

- phosphor-service-notifications: a surface that resumes the expiry of a notification no longer ends a pause that
  another holder still holds.
- phosphor-service-notifications: `NotificationServer` keeps a `desktop-entry` hint only when it is a desktop file ID
  (1 to 255 bytes of letters, digits, `.`, `_` and `-`), without a trailing `.desktop`. Any program on the session
  bus sets the hint, and consumers pass it on.
- phosphor-shell-bar: `FocusedApp` resolves full-color desktop app icons through `AppRegistry` and `ThemeIcon` with
  a `Design.Icon` fallback.
- phosphor-service-sni: `WindowId` uses the StatusNotifierItem signed 32-bit integer type (`i`) instead of unsigned
  `u`, while tolerating legacy unsigned values up to `INT32_MAX`.
- phosphor-shell-launcher: `Launcher` and `LauncherResultRow` render app, pinned tile, and window icons without
  monochrome accent masking, and `WindowsProvider::setAppsProvider()` resolves running window icons from scanned desktop
  entries.
- phosphor-shell-widgets: `ShellIcon` falls back to its built-in fallback vector when a theme icon is unavailable.
- phosphor-shell-widgets: `WindowMapCard` removes hardcoded app icon heuristics and renders `iconName` or `appId` through
  `ThemeIcon`.
- A configure tries the download of CPM.cmake again after a network fault, and the fetch script
  (`-DPHOSPHOR_DEPS_FETCH=<dir>`) does the same for each archive. Each makes three tries at most. A 404 or a wrong
  hash still stops it at once.

### Removed

- phosphor-shell-libs: `KF6::Kirigami` dependency across all shell modules.
- phosphor-shell-bar: `AppearancePanel` and `BarLayoutEditor` unused QML panels.
- phosphor-shell-control-center: `IdleTile` unused quick-settings tile.
- phosphor-shell-dashboard: `Dashboard`, `FullMap`, `CalendarCell`, `MediaCell`, `DesktopCell`, and the `ShortcutGuide`
  field guide card on `Cheatsheet`.
- phosphor-shell-lock: `"Session locked"` state text and lock badge on `LockScreen`.
- phosphor-shell-picker: legacy `Picker` strip (`Picker`, `CandidateThumb`, `PaletteTile`, and `PickerAction`).

### Added

- phosphor-shell-widgets: `ThemeIcon` native Qt Quick XDG icon item with theme lookup, SVG rendering, tinting, and
  HiDPI scaling without a platform theme.
- phosphor-shell-widgets: `WindowThumbnail` captures live Wayland window and output thumbnails over
  `ext-image-copy-capture-v1` through a shared lazy `LiveCaptureCoordinator`. `WindowMapCard`, `PlacementMiniature`,
  and `WorkspaceNavigator` show live previews while visible and fall back cleanly when unavailable.
- phosphor-shell: `PlacementMap` tracks `iconName` window metadata with `setWindowMetadata()`, `setWindowIconName()`,
  `setWindowMetadataSnapshot()`, and `removeWindowMetadata()`, and exposes `iconName` on published cells.
- phosphor-shell-launcher: `WindowsProvider` accepts an optional `iconName` field on native windows and toplevel rows.
- phosphor-shell-dashboard: `ShortcutReferenceModel` and `Cheatsheet` accept compositor-provided `shellBindings` to
  display keycaps and support filtering on shell actions.
- phosphor-theme: `AppearanceStore::matchesSaved()` is true when the values are the saved ones, every key included:
  also the wallpaper palette and traits that the app derives in the background. A reader that publishes only what is
  saved uses it. Apply and "Previewing changes" keep `dirty()`, which ignores those derived values.
- phosphor-shell: `PanelWindow.mapped`. A panel that starts with `mapped: false` gets no layer surface and no
  buffers until the property becomes true. After that, false hides the surface and true shows it. Use it for a
  full-screen overlay that is open only at times.

- phosphor-shell: `Workspaces` exposes `canCreateWorkspace`, `canRemoveWorkspace()`, `createWorkspace()`,
  `removeWorkspace()`, and the `canRemove` model role over `ext-workspace-v1` group and workspace capabilities.
- phosphor-shell: `PlacementMapScreen::registerDropProxy()` registers drop proxies across snapping, tiling, and
  scrolling modes, and `PlacementMapScreen::tabCell()` moves a dragged scrolling window into another column as a tab.
- phosphor-shell-widgets, phosphor-shell-bar: `PlacementMiniature`, `PlacementMap`, and `WorkspaceNavigator` support
  Shift-dropping onto a scrolling column to create a tab.
- phosphor-shell-widgets: `PlacementMiniature.cellDoubleClicked()` tells a double click on a window.
- phosphor-shell: `PlacementMapScreen::moveToDesktop()` resolves offscreen navigation window ids and ignores moves to
  the current desktop.
- phosphor-shell-bar: `PlacementMap` supports keyboard navigation (`Arrows`, `Home`, `End`, and `Enter`), matching
  `WorkspaceNavigator`, with focus indicators and accessible cell focus state.
- phosphor-shell-notifications: `NotificationRulesModel` persists per-app popup suppression and duration rules as atomic
  JSON and evaluates notifications for the shell. `NotificationRulesPanel` provides the per-app rules editor,
  and `NotificationCenter` opens it as a header sub-view.
- phosphor-shell-launcher: `EmojiProvider` searches the bundled Unicode CLDR RGI base emoji catalog with Fitzpatrick
  skin-tone synthesis, persistent recent history and a configurable clipboard writer. `LauncherEmojiGrid` adds the
  category and search grid to `Launcher`, and `LauncherModel::emojiProvider()` exposes the provider.
- phosphor-service-clipboard: `ClipboardService::copyText()` offers UTF-8 plain text directly on the Wayland clipboard
  selection.
- phosphor-shell-filepicker: `FilePickerModel` enumerates XDG places, `$XDG_CONFIG_HOME/gtk-3.0/bookmarks` user
  bookmarks, and mounted volumes with capacity and UDisks2 `ejectDevice()` support. It provides breadcrumbs, sorted
  entries with glob and MIME filters, raster thumbnails, and validated folder creation. It also detects single-file
  overwrites and multi-file `saveFiles` conflicts via `conflictingFiles()`.
- phosphor-shell-libs: depends on `phosphor-components` (`Phosphor.Design`) for `phosphor-shell-*` QML surfaces.
  Service libraries keep linking only `phosphor-libs` and Qt.
- phosphor-shell-bar: `BarHost` uses `Phosphor.Design` `ShellBody` for one drawer that moves chip-to-chip across the
  bar. It supports top and bottom edges, hides text labels on narrow bars, and folds overflowing widgets into one chip.
- phosphor-shell-bar: `OsdDrawerPanel`, `ToastDrawerCard`, and `CompositorStatus` support chip-anchored OSDs, arrival
  notifications, and optional live compositor indicators.
- phosphor-shell-bar: `AppStripWidget`, `DockHost`, `AppWindowsPanel`, and `AppOverflowPanel` provide the bar app strip
  and standalone dock surface on `Phosphor.Design`.
- phosphor-shell-bar: `NetworkPanel` adds hidden-network joining and network search filtering, and `BluetoothPanel` adds
  device search filtering.
- phosphor-shell-bar: `StatsModel`, `StatsCard`, `StatsOverview`, `StatsMemoryMeter`, `StatsDrives`, and `StatsReadout`
  highlight high load and temperature warnings in danger color.
- phosphor-shell-bar: `CalendarPanel` adds an `Add a calendar` action and `addCalendarRequested` signal when no
  calendar account is connected.
- phosphor-service-network: `NetworkHost::connectToHiddenNetwork()` validates SSIDs and creates or updates hidden Wi-Fi
  profiles.
- phosphor-shell-launcher: `AppStripModel` groups pinned desktop apps and live toplevels with workspace filtering,
  per-app or per-window grouping, and window actions. `DesktopEntry` parses `StartupWMClass`.
- phosphor-shell-picker: `AppearanceBar` registers the `appstrip` widget and adds dock and app-scope controls.
- phosphor-shell-power: `PowerMenu` uses a compact `Phosphor.Design` panel with two-press accent-fill confirmation
  for destructive actions and no countdown text.
- phosphor-theme: `AppearanceStore` adds `drawerFused`, `pinnedApps`, dock settings (`dockEnabled`, `dockEdge`,
  `dockIconSize`, `dockMagnify`, `dockAutoHide`), and app-strip display settings (`appsScope`, `appsGrouping`, mark
  switches). It also updates the default bar layout to center the clock and place status, notifications, and power on
  the right.
- phosphor-service-polkit: `PolkitStore`, `PolkitHot`, `PolkitCold`, `PolkitPhase`, `PolkitRequestData`, and
  `PolkitTransition`. PolicyKit conversation state, bounded retry counters, and monotonic request and session
  generations now live in a QObject-free, polkit-qt-free store. `PolkitAgent::store()` exposes read-only access.
- phosphor-service-lock: `LockStore`, `LockHot`, `LockCold`, `LockState`, and `LockTransition`. Session-lock lifecycle
  state, generational lock and authentication epochs, and transition rules now live in a QObject-free, Wayland-free,
  PAM-free store. `LockService::store()` exposes read-only access.
- phosphor-service-session: `SessionStore`, `SessionHot`, `SessionCold`, `SessionAction`, `SessionAvailability`,
  `SessionActionSpec`, and `SleepTransition`. Logind capability state, refresh epochs, and sleep handshake transitions
  now live in a QObject-free, D-Bus-free store. `SessionHost::store()` exposes read-only access.
- phosphor-service-icontheme: `IconThemeStore`, `IconThemeHandle`, `IconDirectoryHot`, `IconDirectoryCold`, and
  `IconDirectoryType`. Parsed XDG icon theme indices and flattened inheritance chains now live in a QObject-free
  generational slot map. The store separates hot and cold directory tables and probes paths with reusable UTF-8 scratch
  buffers.
- phosphor-service-upower: `UPowerStore`, `UPowerDeviceHandle`, `UPowerDeviceHot`, `UPowerDeviceCold`,
  `UPowerDeviceState`, and `UPowerDeviceType`. UPower host and device state now live in a QObject-free generational
  slot map with dense hot and cold arrays and single-pass property updates. `UPowerHost::store()` exposes read-only
  access.
- phosphor-service-brightness: `BrightnessStore`, `BrightnessDeviceHandle`, `BrightnessDeviceHot`,
  `BrightnessDeviceCold`, and `BrightnessKind`. Sysfs and DDC/CI brightness devices now live in a QObject-free
  generational slot map with dense hot and cold arrays. `BrightnessHost::store()` exposes read-only access.
- phosphor-service-nightlight: `NightLightStore`, `NightLightHot`, `NightLightCold`, `ScheduleMode`, and
  `writeGammaTable()`. Night-light scheduling, fade state, and generational inhibition cookies now live in a
  QObject-free, Wayland-free store. `NightLight::store()` exposes read-only access.
- phosphor-theme: Internal `ThemeCore` QObject-free routines for single-pass template placeholder scanning,
  zero-allocation color formatting, WCAG contrast search, and appearance schema validators.
- phosphor-service-pipewire: `PipeWireStore`, `PwNodeHandle`, `PwNodeHot`, `PwNodeCold`, and `PwMediaClass`.
  Active PipeWire node state, pre-extracted metadata, pending route targets, and default resolution sit in a
  QObject-free generational store with dense hot and cold arrays. `PipeWireConnection::store()` and
  `PipeWireHost::store()` expose read-only access.
- phosphor-shell: Internal `ProcParser` QObject-free routines for zero-allocation parsing of `/proc/stat`,
  `/proc/meminfo`, `/proc/cpuinfo`, routing tables, disk statistics, mount info, and DRM card names.
- phosphor-service-sni: `SniItemStore`, `SniItemHandle`, `DBusMenuStore`, `DBusMenuRowHandle`, and `TrayPolicyTable`.
  Live tray item metadata, parsed `com.canonical.dbusmenu` rows, and tray bar and overflow policy now live in
  QObject-free dense hot and cold tables. `StatusNotifierHost::store()` exposes read-only access.
- phosphor-service-network: `NetworkStore`, `NetworkDeviceHandle`, `AccessPointHandle`, and `NetworkConnectionHandle`.
  NetworkManager manager, device, access point, and saved connection state now live in a QObject-free store. It uses
  generational slot maps, dense hot/cold arrays, and single-pass property updates. `NetworkHost::store()` exposes
  read-only access.
- phosphor-shell-picker: Internal `PickerCore` QObject-free routines for stack-allocated ARGB32 color quantization,
  zero-allocation image suffix checks, resolution parsing, token validation, and hash prefix stripping.
- phosphor-shell-dashboard: Internal `ShortcutReferenceStore` with pre-sorted structure-of-arrays tables, bitmask
  scope filters, and pre-normalized search haystacks.
- phosphor-shell-launcher: `AppCatalog`, `AppHandle`, `ScoredApp`, and `FuzzyMatcher::matchScore()`. Scanned desktop
  entries now live in a QObject-free generational slot map with precomputed folded UTF-16 and boundary-bonus tables.
  Queries scan contiguous arrays into caller-supplied `std::pmr` buffers.
- phosphor-service-bluetooth: `BluetoothStore`, `BluetoothAdapterHandle`, and `BluetoothDeviceHandle`. BlueZ adapter
  and device state now live in a QObject-free store with dual generational slot maps and dense hot/cold arrays.
  It runs single-pass property updates and `std::pmr` cascade and filter queries, and `BluetoothHost::store()` exposes
  read-only access.
- phosphor-shell-widgets: `AudioSpectrum::sampleAt()` QML read helper and internal `AudioSpectrumStore` with
  `SpectrumConsumerHandle`. Sanitized spectrum samples now sit in a fixed inline array and consumer lifetimes live in
  a QObject-free generational slot map.
- phosphor-service-mpris: `MprisStore` and `MprisPlayerHandle`. Discovered MPRIS2 player state, property
  sanitization, coalesced position interpolation, and artwork retry schedules now live in a QObject-free generational
  slot map with dense hot/cold arrays. `MprisHost::store()` exposes read-only access.
- phosphor-service-clipboard: `ClipboardHistoryStore` and `ClipboardHandle`. Clipboard history storage,
  hash-prefiltered deduplication, cap eviction, MIME selection, and preview generation now live in a QObject-free
  generational slot map with dense hot/cold arrays. `ClipboardService::historyStore()` exposes read-only access.
- phosphor-popout: `PopoutArbiter` and `PopoutHandle`. Open popout state and exclusivity planning now live in a
  QObject-free generational slot map with dense hot/cold tables and `std::pmr` batch victim collection.
  `PopoutController::arbiter()` exposes read-only access to the table.
- phosphor-service-notifications: `NotificationStore` and `NotificationHandle`. Live notification state now sits in a
  QObject-free generational slot map with dense hot/cold tables, a flat ascending-id index, and deterministic batch
  expiry queries. `NotificationServer::store()` exposes read-only access to the store.
- phosphor-shell: `ShellEngine::addEngineEnvironment()`. It removes an environment variable from the process at once.
  It sets the variable again only while the shell makes each engine and runs the engine hooks. The engines of the
  shell get a setting that the QML runtime reads from the environment, and the programs that the shell starts do not.

### Changed

- phosphor-shell-libs: all shell surfaces now render theme and app icons through `ThemeIcon` instead of
  `KF6::Kirigami`.
- phosphor-shell-bar: the controller of `DarkModePanel` needs a `systemKnown` property. The panel claims a mode of the
  system only while it is true. While the shell has a mode of its own, the value that the controller reads can be the
  shell's own. A controller without the property shows no mode of the system.
- phosphor-service-notifications: `NotificationServer::setExpiryPaused()` takes a holder key, with no default. Each
  holder pauses and resumes the expiry on its own, and the expiry stays paused while any holder holds it.
  `pauseHolderCount()` reports the holders of a notification. `NotificationCenter` pauses as the `center`
  holder. Its signature changed, so the ABI breaks. Rebuild code that uses `NotificationServer`.
- phosphor-shell: `WorkspaceListModel` and `Workspaces` add `m_canRemove`, `m_reloadGeneration`, and
  `m_canCreateWorkspace` data members, breaking ABI. Rebuild code that links `PhosphorShell`.
- phosphor-shell: `PlacementMap`, `PlacementMapScreen`, `PlacementMapParser::Cell`, and
  `PlacementMapParser::WindowMeta` add data members for `iconName` and `frameGeometry` metadata, `hidden`,
  `zoneIds`, availability tracking, and publish gating, breaking ABI. Rebuild code that links `PhosphorShell`.
- phosphor-shell-bar: `CalendarPanel` removes duplicate clock, time-zone, and key-hint text from its drawer layout.
- phosphor-shell-lock: `LockCard` omits idle and dismissing state text while keeping authenticating and error feedback.
- phosphor-service-polkit: `PolkitAgent` now delegates conversation state, retry limits, and request and session
  generation guards to `PolkitStore`. It also guards reentrant destruction and prompt updates with `QPointer` and a
  prompt sequence counter.
- phosphor-service-lock: `LockStateMachine` and `LockService` now delegate lifecycle state and generational
  authentication tracking to `LockStore`. `LockStateMachine` arms the release failsafe before emitting
  `aboutToUnlock()`, prevents duplicate `unlocked()` emissions on synchronous compositor teardown, and guards
  reentrant signal delivery with `QPointer`. `PamAuthenticator` moves its internal `PamResult` out of the anonymous
  namespace and checks allocation failure in the echo-on PAM prompt path.
- phosphor-service-session: `SessionHost` now delegates capability storage, refresh epoch validation, inhibitor
  generations, and `PrepareForSleep` handshake transitions to `SessionStore`. It arms the safety timeout before
  emitting `aboutToSleep()` and guards reentrant signal delivery with `QPointer`.
- phosphor-service-icontheme: `IconThemeResolver` now delegates `index.theme` parsing and path probing to
  `IconThemeStore`. It replaces its concatenated-key `QHash` and `QQueue` cache with a fixed-capacity open-addressed
  FIFO cache that uses zero-allocation `QStringView` lookups. `IconThemeResolver::decodePixmaps()` decodes contiguous
  rows directly through `QImage::bits()`. `IconThemeResolver` also exposes its `themeName` property and `iconForName()`
  to QML. `IconImageProvider` moves its static registry behind an internal transparent-lookup table with a
  zero-allocation `QStringView` fast path and preserves images on zero-dimension `requestedSize`. Removing private
  static `s_mutex` and `s_registry` symbols from `IconImageProvider` breaks the ABI. Rebuild code that uses it.
- phosphor-service-upower: `UPowerHost` tracks root and device property updates through one service-scoped
  `PropertiesChanged` subscription and materializes `UPowerDevice` facades lazily. `UPowerDeviceModel` reads
  directly from `UPowerStore` through generational handles, batches role updates, and caches `roleNames()`, so its
  member layout changed and the ABI breaks. Rebuild code that uses it.
- phosphor-service-brightness: `BrightnessHost` scans sysfs directly, shares one file watcher across all sysfs
  devices, and materializes `BrightnessDevice` facades lazily. Sysfs attribute reads use stack buffers with zero heap
  allocation. `BrightnessDeviceModel` reads directly from `BrightnessStore` through generational handles and caches
  `roleNames()`, so its member layout changed and the ABI breaks. Rebuild code that uses it.
- phosphor-service-nightlight: `whitePoint()` precomputes a contiguous spectrum table. Internal hours and location
  schedule evaluation avoids heap allocation and caches latitude sine and cosine. The Wayland gamma backend reuses
  one ramp buffer through `writeGammaTable()`, and `NightLight` delegates state to `NightLightStore`.
- phosphor-shell-bar: `StatsModel` now reads `SystemStats.snapshot` once per tick and uses `switch` lookups without
  per-call object allocations. `StatsMemoryMeter`, `StatsFacts`, `StatsDrives`, and `StatsDetails` keep repeater
  delegates alive across live updates. `StatsHistory` computes network peaks without temporary arrays, and hidden
  `StatsChart` instances skip history queries and path generation.
- phosphor-theme: `TemplateEngine::render()` scans placeholders in one pass over a stack-allocated sorted token table
  without regular expressions. `ShellPalette`, `PaletteStore`, and `AppearanceStore` use packed color tables, cached
  defaults and presets, and `ThemeCore` validators.
- phosphor-service-pipewire: `PipeWireConnection`, `PipeWireHost`, `PwNode`, and `PwNodeModel` now delegate node state
  and filtering to `PipeWireStore`. Loop-thread callbacks filter non-audio globals before parsing dictionaries and
  stage up to 8 channels inline. `PwNodeModel` uses internal observer notifications and dense handle arrays instead of
  per-node `QObject` connections.
- phosphor-shell: `SystemUsage`, `SystemStatsReader`, `SystemStatsGpu`, and `SystemStats` now use `ProcParser`,
  reused read buffers, cached NVML symbols, and scalar bucket aggregation. `WorkspaceState` stores pending entries
  in dense structure-of-arrays tables, and `PlacementMapParser` parses strip tiles in one pass.
- phosphor-service-sni: `StatusNotifierItemModel`, `DBusMenuModel`, and `TrayItems` now delegate state to
  `SniItemStore`, `DBusMenuStore`, and `TrayPolicyTable`. `StatusNotifierItemModel` and `DBusMenuModel` cache
  `roleNames()` and emit narrow role masks, and `TrayItems` updates changed rows incrementally and partitions over
  integer indices.
- phosphor-service-network: `NetworkHost` and `AccessPointModel` now use one service-scoped `PropertiesChanged`
  subscription, `NetworkConnectionModel` uses one service-scoped `Updated` subscription, and QObject facades
  materialize lazily. `NetworkDeviceModel`, `AccessPointModel`, and `NetworkConnectionModel` read directly from
  `NetworkStore` through generational handles, so their member layouts changed and the ABI breaks. Rebuild code that
  uses them.
- phosphor-shell-picker: `AppearanceLibrary` and `ThemePresets` cache immutable preset and palette tables, index
  rescans in linear time, and delegate hot-path work to `PickerCore`. `WallpaperCandidates` uses `PickerCore`
  suffix and resolution helpers, and `RetintController::applyToStore()` filters brand stops in one pass.
- phosphor-shell-dashboard: `ShortcutReferenceModel` now delegates indexing, filtering, and family collapsing to
  `ShortcutReferenceStore`. `ShortcutCatalog` validates and parses catalog JSON in a single pass.
- phosphor-shell-launcher: `FuzzyMatcher` narrows its dynamic programming window before allocating and runs a two-row
  score-only pass. `DesktopEntry` parses UTF-8 lines directly without a temporary `QHash`, and `ClipboardProvider`,
  `WindowsProvider`, and `LauncherModel` use stack `std::pmr` scratch and cached metadata. `DesktopEntry`,
  `AppsProvider`, `WindowsProvider`, and `LauncherModel` changed member layouts, so their ABI breaks. Rebuild code that
  uses them.
- phosphor-service-bluetooth: `BluetoothHost` now tracks property changes with one service-scoped `PropertiesChanged`
  subscription and creates `BluetoothAdapter` and `BluetoothDevice` facades lazily. `BluetoothAdapterModel` and
  `BluetoothDeviceModel` read directly from `BluetoothStore` through generational handles, so their member layouts
  changed and the ABI breaks. Rebuild code that uses them.
- phosphor-shell-lock: `KeyboardState` compiles keymaps directly from a `std::string_view` buffer and caches layout
  names and the Caps Lock modifier index on load. Modifier updates no longer decode UTF-8 or look up modifier names.
- phosphor-shell-widgets: `AudioSpectrum` now delegates sample storage and consumer tracking to `AudioSpectrumStore`
  and materializes its `QVariantList` cache lazily on read.
- phosphor-service-mpris: `MprisHost` now uses global `PropertiesChanged` and `Seeked` bus subscriptions, runs
  coalesced timers, and creates `MprisPlayer` facades lazily. `MprisPlayerModel` reads directly from `MprisStore`
  through generational handles, so its member layout changed and the ABI breaks. Rebuild code that uses it.
- phosphor-service-clipboard: `ClipboardHistoryModel` now delegates state to `ClipboardHistoryStore`, moves duplicates
  with `beginMoveRows` without recomputing previews, and evicts excess entries in one batch `beginRemoveRows`.
  Preview generation stops after 120 simplified ASCII characters instead of decoding the full payload.
- phosphor-popout: `PopoutController` delegates arbitration state to `PopoutArbiter` and sweeps victims through stack
  `std::pmr` scratch buffers instead of heap-allocated `QStringList` snapshots.
- phosphor-service-notifications: `NotificationServer` now uses one coalesced expiry timer and creates `Notification`
  QObject facades lazily. `Notification` and `NotificationModel` delegate to `NotificationStore` through generational
  handles, so their member layouts changed and the ABI breaks. Rebuild code that uses them.
- phosphor-shell: `ShellEngine` has a new member, so its size changed and the ABI breaks. Rebuild code that uses it.
- The libraries need Qt 6.11 or newer. The configure stops with an error on Qt 6.10. `QT_MIN_VERSION` is 6.11.0, and
  each installed CMake package config asks for Qt 6.11.
- The messages use American spelling, for example "Pairing was canceled by the device." in the Bluetooth panel.
- More messages use American spelling, for example "non-JSON-serializable property" in phosphor-shell.

## [0.2.0] - 2026-12-04

### Added

- The STATIC QML modules are installed and exported with their plugins, as in phosphor-libs 0.2.0. A program that
  links an installed phosphor-shell-libs links `<Package>::<Package>Qml` and `<Package>Qmlplugin`, as with the tree.
  The surface libraries, which had no install rules, each install a package of their own (`PhosphorShellBar`,
  `PhosphorShellWidgets` and the others), with the headers of `phosphor-shell-lock` and `phosphor-shell-picker`. The
  qmldir files are in `<libdir>/phosphor-libs/qml`, and `<Package>_STATIC_QML_IMPORT_PATH` names that directory for
  `qt_import_qml_plugins()`.
- An app can embed the libraries (phosphor-libs' `PHOSPHOR_EMBED_APP`): the install then holds only the shared
  libraries that the app's programs link, in the app's own directory. Every install rule goes through the functions of
  phosphor-libs' `cmake/PhosphorSuite.cmake`.
- `phosphor-theme` names all 50 Material 3 color roles that matugen 4.2 gives. `TokenNames` had 22 of them. The
  built-in palette has a value for each role, and `Theme` has an accessor for each. `TokenNames::MaterialRoles` lists
  the roles, and `MaxPaletteTokens` is the largest number of tokens in a palette.

### Changed

- The libraries build against phosphor-libs 0.2.0 (commit `f07072a3`), whose phosphor-ipc API changed.
- The Light preset of the picker sets every Material 3 role. Before, a role that it left out kept the value of the
  palette that was active before it.
- A palette can hold 96 tokens. The limit was 48, which is less than the 50 roles of a matugen palette.
- The libraries' tests build only in this repository's own build, or in a library configured on its own. An app or
  the workspace superbuild that adds the tree with `BUILD_TESTING` on no longer builds them.
- The clipboard history service watches the clipboard through `ext-data-control-v1` when the compositor has it
  (phosphor-libs `bcad89a2`), and through `wlr-data-control` only when it does not. On KWin, which has only the ext
  protocol, clipboard history now works.

### Fixed

- `phosphor-shell` installs `PhosphorShell/QmlRegistration.h`, which declares `registerQmlTypes()`. A program that
  linked the installed library could not register the `Phosphor.Shell` types.

## [0.1.0] - 2026-11-26

The first release. It has 28 libraries: `phosphor-popout`, `phosphor-service-bluetooth`, `phosphor-service-brightness`, `phosphor-service-clipboard`, `phosphor-service-icontheme`, `phosphor-service-lock`, `phosphor-service-mpris`, `phosphor-service-network`, `phosphor-service-nightlight`, `phosphor-service-notifications`, `phosphor-service-pipewire`, `phosphor-service-polkit`, `phosphor-service-session`, `phosphor-service-sni`, `phosphor-service-upower`, `phosphor-shell-bar`, `phosphor-shell-control-center`, `phosphor-shell-dashboard`, `phosphor-shell-launcher`, `phosphor-shell-lock`, `phosphor-shell-notifications`, `phosphor-shell-osd`, `phosphor-shell-picker`, `phosphor-shell-polkit`, `phosphor-shell-power`, `phosphor-shell-widgets`, `phosphor-shell`, `phosphor-theme`. The tag `v0.1.0` is commit `5bfa3764`, which Lambent pins.

[Unreleased]: https://git.phosphor-works.org/phosphor-works-archive/phosphor-shell-libs/compare/v0.2.0...HEAD
[0.2.0]: https://git.phosphor-works.org/phosphor-works-archive/phosphor-shell-libs/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/phosphorworks/phosphor-shell-libs/releases/tag/v0.1.0
