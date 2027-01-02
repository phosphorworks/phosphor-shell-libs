// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/NodeId.h>
#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

namespace PhosphorServiceFiles {
Q_NAMESPACE_EXPORT(PHOSPHORSERVICEFILES_EXPORT)

/// What an entry of a folder is for the user. A link has the kind of its
/// target.
enum class EntryKind : quint8 {
    Folder,
    /// A `.desktop` file with `Type=Application`.
    AppLink,
    /// A `.desktop` file with `Type=Link` and a URL.
    LocationLink,
    /// A file with an `image/` MIME type.
    Picture,
    /// Each other entry, also a dangling link, a FIFO and a socket.
    File,
    /// A file with a MIME type of an archive (`isArchiveType()`).
    Archive,
};
Q_ENUM_NS(EntryKind)

/// What the model knows about the desktop folder. Only `Ready` has entries.
enum class FolderState : quint8 {
    /// The first scan has not ended.
    Loading,
    Ready,
    /// The desktop folder is the home folder. Its files are not shown.
    HomeFolder,
    /// There is no folder at the path.
    Missing,
    /// There is something else than a folder at the path.
    NotAFolder,
    /// The folder is there, but the system does not let the user read it.
    Unreadable,
};
Q_ENUM_NS(FolderState)

enum class SortKey : quint8 {
    /// The label, with the rules of the user's language and numbers by value.
    Name,
    /// The kind, then the MIME type. An archive counts as a `File` here.
    Type,
    Size,
    Modified,
    /// No sort key. The rows keep their order, and new entries come last.
    Manual,
};
Q_ENUM_NS(SortKey)

/// Why a text cannot be the name of a file.
enum class FileNameError : quint8 {
    Empty,
    /// The name has a "/".
    HasSlash,
    /// The name has a NUL character.
    HasNul,
    /// The name is "." or "..".
    IsDotOrDotDot,
    /// The name is longer than 255 bytes of UTF-8.
    TooLong,
    /// The name has half of a surrogate pair, which UTF-8 cannot hold.
    NotUnicode,
    /// The disk refuses a character of the name, such as ":" on FAT. Only the
    /// disk can tell, so `checkFileName()` does not give this error.
    RefusedByDisk,
};
Q_ENUM_NS(FileNameError)

/// What `FileActions` can do.
enum class FileAction : quint8 {
    NoAction,
    NewFolder,
    NewTextFile,
    Rename,
    MakeLink,
    MoveToTrash,
    /// Changes nothing.
    ListTrash,
    /// It cannot be undone.
    EmptyTrash,
    Copy,
    Duplicate,
    Move,
    /// A new archive (`FileActions::pack()`).
    Pack,
};
Q_ENUM_NS(FileAction)

/// Why an action failed. Each one wants another text for the user.
enum class FileActionError : quint8 {
    NoError,
    /// The name cannot be the name of a file. `nameError` tells why.
    InvalidName,
    /// Another entry has the name.
    Exists,
    /// The entry is not there.
    SourceMissing,
    /// The entry is a link that leads to no file.
    DanglingTarget,
    NoPermission,
    ReadOnlyDisk,
    /// The disk or the quota of the user is full.
    DiskFull,
    /// The folder is the home folder, is missing or cannot be read.
    /// `folderState` tells which.
    FolderUnusable,
    /// Another program changed or replaced the entry. So the action leaves it
    /// alone. For `moveAppLinksToTrash()`, the entry is no link to the app, or
    /// the app is not installed.
    ChangedSince,
    /// The disk has no links, or no rename that never replaces a file. Or the template is not a plain file.
    NotSupported,
    NothingToUndo,
    /// The place of the entry has no trash that the user can use. The entry
    /// stays where it is.
    NoTrash,
    /// The entry to bring back is not in the trash any more, or `emptyTrash()` takes it away just
    /// now, or gave it a hidden name there. Or there is no trash that the user can use at its place,
    /// such as when the disk is not mounted. `reason` tells which one. The undo of a "Replace" then
    /// changes nothing, also when no look in the trash is possible. When `replacedState` is
    /// `InTrash`, the entry is there, but that trash cannot be used.
    NotInTrash,
    /// `FileActions::cancel()` stopped the action.
    Canceled,
    /// The list of the trash is not the newest one, or it was used already.
    /// Nothing was removed.
    UnknownList,
    /// The undo brought the entry back, but an `emptyTrash()` had removed files
    /// of it before.
    PartlyRemoved,
    /// The target folder is the folder to copy, or is in it.
    IntoItself,
    /// The entry is or has a pipe, a socket or a device.
    SpecialFile,
    /// Another disk is mounted in the folder to copy.
    OtherMount,
    /// The disk cannot hold a file of this size, or the file has no end.
    TooLarge,
    /// The entry is in the folder that it would replace, or is that folder.
    InsideReplaced,
    /// A trash of the user is in the folder to replace, or is that folder.
    TrashInReplaced,
    /// A later entry of the same call is in the folder to replace, or is that folder. `reason`
    /// has its name.
    NeedsReplaced,
    /// Only for `EmptyTrash`: an undo used this file at that moment. So the entry stays in the
    /// trash. Each hard link of a file is the same file here.
    UsedByUndo,
    /// The new entry of a move to another disk got its name, but its source could not go
    /// as it should. `FileActionFailure::outcome` tells what is where.
    SourceKept,
    /// Only for `Pack`: an archive cannot hold the name of an entry. It is not UTF-8, it has a
    /// backslash, or the path to it is too long. `FileActionFailure::refusedName` has the name.
    NameNotPackable,
    /// Another fault of the system. `reason` has its text.
    OtherError,
};
Q_ENUM_NS(FileActionError)

/// What is on the disk after an action on one entry failed. The original is the entry
/// that the action worked on. For an undo, it is the entry that goes back. The new one
/// is what the action makes at the other place. It tells what the action did, and
/// another program can change more. The text for the user comes from this value.
enum class FileOutcome : quint8 {
    /// The action left the original as it was, and there is no new one. A copy can be there
    /// with a hidden name only (`FileActionFailure::hiddenNames`).
    Unchanged,
    /// The new one is there, and the library found no missing part of the original. Only a move and
    /// its undo look for one. An entry that another program put at the name of the original counts
    /// too, such as after a save. When the disk does not show the new one after its copy, the
    /// value is the same.
    BothStay,
    /// Only a part of the original is there, or the disk does not show a part of it after its
    /// removal failed. Another program can have taken the other part away.
    /// `FileActionFailure::isNewComplete` tells if the new one is there and has all that is left
    /// too. When it is false, another program can have deleted the new one, so a text must not
    /// say that the new one is there.
    OriginalPartial,
    /// The original is gone, or its disk does not tell that it is there. So nobody must trust
    /// in it. `FileActionFailure::newName` is the name of the new one, and `isNewComplete` tells
    /// if it has each file. When the name is empty, the new one has only a hidden name
    /// (`hiddenNames`). With the error `SourceMissing`, or after a cancel, there can be no new
    /// one at all.
    OriginalGone,
    /// The new one has only a part of its files. The others were deleted before, by an
    /// `emptyTrash()`.
    NewPartial,
};
Q_ENUM_NS(FileOutcome)

/// Where the old entry of a "Replace" is when it did not come back to its name.
enum class ReplacedState : quint8 {
    /// It has its name, or an undo can bring it back, or the action replaced nothing. So nobody
    /// has to tell anything.
    NotTold,
    /// A look after the failure found it in the trash.
    InTrash,
    /// No look told where it is, such as after a read error, without the disk of the trash, or while
    /// an `emptyTrash()` works on it or after that gave it a hidden name. It can be in the trash.
    CanBeInTrash,
    /// A look into the trash showed that it is not there any more.
    NotInTrash,
};
Q_ENUM_NS(ReplacedState)

/// Where the target folder of an action was when the action failed. For the undo of a move,
/// it is the folder that the entry goes back to.
enum class TargetFolder : quint8 {
    /// The folder is at its place, or the action did not come so far that it had one.
    AtItsPlace,
    /// It has another path now: it, or a folder above it, was moved or got another name. The
    /// trash is such a place too. What the action made in it went with it.
    Moved,
    /// It was deleted.
    Deleted,
    /// The library cannot know where it is. That is so when the undo of a move finds no folder,
    /// when a disk goes away, and when the path of the folder gives a read error. After such
    /// an error, it can be at its place.
    NotFound,
};
Q_ENUM_NS(TargetFolder)

/// What a copy or a move does with a file whose name is taken.
/// 0 is no answer, because QML makes a 0 of each value that is no number.
/// The type is large, so that no other number becomes an answer when QML passes it.
enum class FileConflictAnswer : quint32 {
    /// The file stays where it is.
    Skip = 1,
    /// The new one gets the next free number.
    KeepBoth,
    /// The old one goes to the trash, as a whole. When that is not possible, nothing
    /// changes. See `FileConflict::canReplace`.
    Replace,
};
Q_ENUM_NS(FileConflictAnswer)

/// Why a paste of `FileClipboard` did nothing.
enum class FilePasteError : quint8 {
    NoError,
    /// The clipboard has no files, or it has not given them yet.
    NoFiles,
    /// The list has a file that is not on this computer.
    NotLocal,
    /// The list is damaged, or it has a path that is not allowed.
    InvalidList,
    /// The list has too many files or bytes.
    TooLarge,
    /// The files of this cut are pasted already, or the paste still runs.
    CutIsUsed,
    /// There is no folder: `actions` is not set or has none, or the call gave none.
    NoFolder,
};
Q_ENUM_NS(FilePasteError)

/// One entry of a folder, as plain data. All text comes from other programs.
struct FileEntry
{
    /// The exact bytes of the name on the disk. It is the key of the entry in
    /// its folder. Use it for each action on the file.
    QByteArray fileName;
    /// `fileName` as text. A name that is not valid UTF-8 has U+FFFD for each
    /// bad byte, and `nameIsUtf8` is false.
    QString name;
    /// The text for the view, always safe to show (`displayText()`). It is the
    /// name, or `appName` for a location link and for an app that may launch.
    /// An app that may not launch shows its file name, so that a downloaded
    /// file cannot take the name of another one.
    QString label;
    /// The absolute path. Empty when `nameIsUtf8` is false, because no text
    /// can name that file.
    QString path;
    QString mimeType;
    /// The text of the link, when `isSymlink` is true.
    QString linkTarget;
    /// From a `.desktop` file: `Name` in the user's language, `Icon` and
    /// `URL`. The values are not checked.
    QString appName;
    QString icon;
    QString url;
    /// The installed apps that this entry is a link to, as the ids of the
    /// Desktop Entry Specification, such as "org.example.a.desktop". It is a link
    /// when `Name` (with no language), `Exec`, `Path` and `Terminal` are those of the app. More than
    /// one app can have the same ones. Empty for each other entry.
    QStringList appIds;
    /// The identity of the entry itself. For a link, it is that of the link. `toText()`
    /// gives it for `FileActions`. Its inode is 0 when the system tells nothing about the
    /// entry.
    NodeId id;
    /// The size in bytes and the modification time in nanoseconds since 1970.
    /// For a link, they are those of the target. The size of a folder is 0.
    qint64 size = 0;
    qint64 modified = 0;
    /// The time of the last change of the file, of its rights or of one of its names,
    /// in nanoseconds since 1970. A program cannot set it. For a link, it is the later one
    /// of the link and the target. It tells a view to read the content again.
    qint64 changed = 0;
    EntryKind kind = EntryKind::File;
    bool nameIsUtf8 = true;
    bool isSymlink = false;
    /// The target of the link is missing or cannot be reached, or the link
    /// leads back to itself.
    bool isDangling = false;
    /// The name starts with "." or ends with "~".
    bool isHidden = false;
    /// The entry is an app link, and the user allowed its present content. A
    /// link to an app that only root can change needs no approval. It is a hint
    /// for the view, and `AppLinks::launch()` checks again.
    bool mayLaunch = false;
    /// The entry is a link to an app that only root can change. It needs no approval, so there is
    /// none to take back.
    bool isSystemApp = false;

    [[nodiscard]] bool operator==(const FileEntry&) const = default;
};

} // namespace PhosphorServiceFiles
