// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/FileEntry.h>
#include <PhosphorServiceFiles/FileTransfer.h>
#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QByteArray>
#include <QByteArrayList>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

namespace PhosphorServiceFiles {

struct TransferRequest;

/// One entry that an action on several entries left as it was.
struct PHOSPHORSERVICEFILES_EXPORT FileActionFailure
{
    Q_GADGET
    Q_PROPERTY(QByteArray fileName MEMBER fileName)
    Q_PROPERTY(PhosphorServiceFiles::FileActionError error MEMBER error)
    Q_PROPERTY(QString reason MEMBER reason)
    Q_PROPERTY(bool isPartial MEMBER isPartial)
    Q_PROPERTY(PhosphorServiceFiles::FileOutcome outcome MEMBER outcome)
    Q_PROPERTY(bool isNewComplete MEMBER isNewComplete)
    Q_PROPERTY(QByteArrayList hiddenNames MEMBER hiddenNames)
    Q_PROPERTY(QByteArray newName MEMBER newName)
    Q_PROPERTY(PhosphorServiceFiles::TargetFolder targetFolder MEMBER targetFolder)
    Q_PROPERTY(PhosphorServiceFiles::FileActionError writeError MEMBER writeError)
    Q_PROPERTY(bool canBeInTrash MEMBER canBeInTrash)
    Q_PROPERTY(bool isInTrash MEMBER isInTrash)
    Q_PROPERTY(bool isUnsure MEMBER isUnsure)
    Q_PROPERTY(QByteArray oldFolder MEMBER oldFolder)
    Q_PROPERTY(QByteArray oldName MEMBER oldName)
    Q_PROPERTY(bool canOriginalBeThere MEMBER canOriginalBeThere)
    Q_PROPERTY(bool hasHiddenCopy MEMBER hasHiddenCopy)
    Q_PROPERTY(bool isOriginalHidden MEMBER isOriginalHidden)
    Q_PROPERTY(QByteArray replacedAt MEMBER replacedAt)
    Q_PROPERTY(PhosphorServiceFiles::ReplacedState replacedState MEMBER replacedState)
    Q_PROPERTY(QByteArray refusedName MEMBER refusedName)

public:
    /// The exact bytes of the name or the path that the call gave. For
    /// `EmptyTrash`, it is the name in the trash. For `ListTrash`, it is the path
    /// of a trash that cannot be read.
    QByteArray fileName;
    FileActionError error = FileActionError::NoError;
    /// In English, for a log.
    QString reason;
    /// Files of the entry are gone, and they cannot come back. An earlier call of
    /// this process can have removed them.
    bool isPartial = false;
    /// What is on the disk now. For the undo of a "Replace", it is about the new entry, also
    /// when only the old one did not come back. That is then `OriginalGone`, because the
    /// new one went back.
    FileOutcome outcome = FileOutcome::Unchanged;
    /// Only for `OriginalPartial` and `OriginalGone`. For `OriginalGone` after a move or its
    /// undo: the new one has all that the original had before the copy. It is always false
    /// after a copy, with a `writeError`, and when the disk does not show the new one. For
    /// `OriginalPartial`: all that is left of the original is in the new one too, as it was
    /// at the copy (the same identity, size and time). It is false when
    /// the library cannot know that. It tells nothing about a change of another program
    /// inside a new folder. Two changes of the original in a very short moment are not
    /// seen: a file that comes into a folder after its last read, and a write with
    /// the same size and time while a file gets its name back.
    bool isNewComplete = false;
    /// Each hidden name that this entry left behind, as in
    /// `FileActionResult::hiddenNames`.
    QByteArrayList hiddenNames = {};
    /// Only for a copy, a move and the undo of a move: the exact bytes of the name that the
    /// new one has in the target folder. It can have a number, also after an undo. When the
    /// disk refuses the look, it is the name that the new one can have. Empty when there is no
    /// new one, when it has only a hidden name, and when another program took it away.
    QByteArray newName = {};
    /// Only for a copy, a move and the undo of a move.
    TargetFolder targetFolder = TargetFolder::AtItsPlace;
    /// Only for a copy, a move and the undo of a move: the new one stays, but its disk reported
    /// this error at the last write. So a part of it can be lost, such as after a power cut.
    /// `NoError` when there is no such error.
    FileActionError writeError = FileActionError::NoError;
    /// Only for a move to the trash and the undo of a copy: the disk failed, or an
    /// `emptyTrash()` worked on the entry at that moment, and the library cannot know if the entry
    /// went to the trash. It is at its name, in the trash, or at both. False when the looks showed
    /// where it is. When that is the trash, `reason` tells it.
    bool canBeInTrash = false;
    /// Only for `EmptyTrash` and the undo of a move to the trash: a look after the failure found
    /// the entry in the trash, for `EmptyTrash` also with the new or hidden name that `reason`
    /// tells. False in each other case: the look failed, the trash is being emptied by another
    /// call, or the entry is not at its place in the trash any more.
    bool isInTrash = false;
    /// Only for `EmptyTrash`: the library possibly put the entry into the trash by mistake, so
    /// only the user can tell if it belongs there. It stays at each call.
    bool isUnsure = false;
    /// Only for the undo of a move: the path of the folder that this entry goes back to, as
    /// its exact bytes. The entries of one call can have different ones. With a `newName`, the
    /// entry is back there, and `outcome` tells what is left of the other one.
    QByteArray oldFolder = {};
    /// Only for the undo of a move: the exact bytes of the name that the entry had in
    /// `oldFolder`. `fileName` can differ, because the move can have given it a number. With
    /// another `newName`, the entry is back with a wrong name.
    QByteArray oldName = {};
    /// Only with `OriginalGone`: the disk did not show if the original is gone, such as after a
    /// read error, so it can still be there. After the undo of a move, the original is the one
    /// that goes back.
    bool canOriginalBeThere = false;
    /// Only for a copy, a move and the undo of a move: the new one is in the target folder, but it
    /// has only a hidden name, which `hiddenNames` has. With `Unchanged`, it is complete. With
    /// `OriginalGone`, `isNewComplete` tells that. False when the hidden names are of something
    /// else, and when the library does not know if the copy next to its original is complete.
    bool hasHiddenCopy = false;
    /// Only for a move and its undo: the original, or a file in it, got a hidden name for its
    /// removal and can still have it. `hiddenNames` has it. This counts also with `OriginalGone`.
    bool isOriginalHidden = false;
    /// Only for a "Replace" and its undo: the path in the trash of the old entry, which did not
    /// come back. It is set only after a look in the trash. Empty when the entry has its
    /// name, when it is gone, when an `emptyTrash()` gave it another name in the trash, and when
    /// an undo can bring it back, also the next one after a `cancel()`.
    QByteArray replacedAt = {};
    /// What the look in the trash showed about that old entry.
    ReplacedState replacedState = ReplacedState::NotTold;
    /// Only for `NameNotPackable`: the exact bytes of the name. The entry can be in a folder of the
    /// call. For the user, show it with `displayText()`.
    QByteArray refusedName = {};

    [[nodiscard]] bool operator==(const FileActionFailure&) const = default;
};

/// The end of one action, as plain data.
struct PHOSPHORSERVICEFILES_EXPORT FileActionResult
{
    Q_GADGET
    Q_PROPERTY(quint64 id MEMBER id)
    Q_PROPERTY(PhosphorServiceFiles::FileAction action MEMBER action)
    Q_PROPERTY(bool isUndo MEMBER isUndo)
    Q_PROPERTY(PhosphorServiceFiles::FileActionError error MEMBER error)
    Q_PROPERTY(QByteArray fileName MEMBER fileName)
    Q_PROPERTY(PhosphorServiceFiles::FileNameError nameError MEMBER nameError)
    Q_PROPERTY(PhosphorServiceFiles::FolderState folderState MEMBER folderState)
    Q_PROPERTY(QString reason MEMBER reason)
    Q_PROPERTY(QByteArrayList fileNames MEMBER fileNames)
    Q_PROPERTY(QByteArrayList oldNames MEMBER oldNames)
    Q_PROPERTY(QByteArrayList undoNames MEMBER undoNames)
    Q_PROPERTY(QByteArray undoFolder MEMBER undoFolder)
    Q_PROPERTY(QStringList fileIds MEMBER fileIds)
    Q_PROPERTY(QList<PhosphorServiceFiles::FileActionFailure> failures MEMBER failures)
    Q_PROPERTY(quint64 count MEMBER count)
    Q_PROPERTY(bool isSizeKnown MEMBER isSizeKnown)
    Q_PROPERTY(quint64 size MEMBER size)
    Q_PROPERTY(QByteArrayList skipped MEMBER skipped)
    Q_PROPERTY(QByteArrayList hiddenNames MEMBER hiddenNames)
    Q_PROPERTY(bool canBeInTrash MEMBER canBeInTrash)

public:
    /// What the call returned.
    quint64 id = 0;
    /// What the call did. For an undo, it is the action that was undone.
    FileAction action = FileAction::NoAction;
    bool isUndo = false;
    /// When an action on several entries has failures, it is the error of the
    /// first one. The action still did its work on the other entries.
    FileActionError error = FileActionError::NoError;
    /// The exact bytes of the name that the entry has now (`FileEntry::fileName`).
    /// After the undo of a new entry, it is the name of the removed entry.
    /// After a failure, it is empty. But when another program took the old
    /// name of an entry during the action, the entry has this name now. When the disk
    /// reported an error for the rename and refused the look, the entry can have it.
    QByteArray fileName;
    /// Only for `InvalidName`.
    FileNameError nameError = FileNameError::Empty;
    /// Only for `FolderUnusable`: why, as in `DesktopFolderModel::state`.
    FolderState folderState = FolderState::Ready;
    /// Why the action failed, in English, for a log. It is not a text for the
    /// user. An action that worked can have one too, when a hidden name of a copy
    /// stays on a disk with no safe rename.
    QString reason;
    /// Only for an action on several entries (`MoveToTrash`, `Copy`, `Duplicate`,
    /// `Move`, `renameAll()` and the undo of these): the names of those that it moved,
    /// made or renamed. An entry that another program took away during the action is not
    /// in it. For `Pack`, it is the one name of the archive.
    QByteArrayList fileNames;
    /// Only for `rename()`, `renameAll()` and their undo: the name before the action, of
    /// `fileName`, or of each entry in `fileNames`, in the same order. An entry that already had its name is there too.
    /// An entry of `failures` is there only when its new name can have a file because of the call.
    QByteArrayList oldNames;
    /// Only for an undo, also for one that failed: the name that each entry of the step got from
    /// the action, in the order of the action. For a move to the trash, it is the name before. A
    /// text for the user names the entry with it. Empty for `NothingToUndo`.
    QByteArrayList undoNames;
    /// Only for the undo of `Copy`, `Duplicate`, `Move`, `Pack` and `makeFromTemplate()`: the exact bytes of the path
    /// of the folder that the action put its entries in. An entry that did not go back is there.
    QByteArray undoFolder;
    /// Only for `rename()`, `renameAll()` and their undo, and for `makeFolder()`, `makeTextFile()` and
    /// `makeLink()`: which file has the name now, as the role `fileId`. It is the id of `fileName`, or one
    /// for each of `fileNames`. A row with this name and another id shows another file, or it is from
    /// before the action.
    QStringList fileIds;
    /// Only for an action on several entries (`EmptyTrash` too): each one that
    /// failed. It is empty when the action could not begin, and `error` then
    /// counts for all entries. It also has the entry that a `cancel()`
    /// stopped, and one that an undo brought back in part. After a `cancel()` of
    /// `EmptyTrash`, the entries that had no turn are not in it.
    QList<FileActionFailure> failures;
    /// For `ListTrash`: how many entries the list has. For `Copy`,
    /// `Duplicate`, `Move` and `Pack`: how many entries it made or moved. For their undo: how many
    /// entries it had to take back, with those that had no turn after a `cancel()`.
    quint64 count = 0;
    /// Only for `ListTrash`: `size` counts. It is false when a part of the trash
    /// could not be opened or read, when another disk is mounted in an entry, when a file
    /// has more than one hard link, and when the count took longer than 2 s. The list
    /// still works then.
    bool isSizeKnown = false;
    /// The bytes of all files in the entries of the list. A file that moves during the
    /// count can be missing, or count twice.
    quint64 size = 0;
    /// Only for `Copy` and `Move`, as the call gave it: what the user did not want
    /// (`FileConflictAnswer::Skip`), and what is in the target folder of a move
    /// already. It is no failure.
    QByteArrayList skipped;
    /// Only for `Copy`, `Duplicate`, `Move`, `Pack`, `makeFromTemplate()` and the undo of a move: each entry with a
    /// hidden name (`.phosphor-` and a number) that could not go away. It is in the
    /// folder of the original or of the new one. For a file in a folder, it is the path
    /// from that folder on. Entries that worked can have one too.
    QByteArrayList hiddenNames;
    /// Only for the undo of a new file, which has no `failures`. It is as
    /// `FileActionFailure::canBeInTrash`.
    bool canBeInTrash = false;
};

/// Acts on the files of one folder, normally `DesktopFolderModel::folder`.
///
/// Each call returns at once with an id. The actions run in a thread of their
/// own, in the order of the calls, and each one gives `finished()` with its id.
/// No two calls in the process have the same id, also of different objects.
/// No action follows a link. Only the answer "Replace" replaces an entry, which
/// then goes to the trash. Only `emptyTrash()` and a move to another disk delete a
/// file. The README tells what other programs can still do during an action.
///
/// The destructor and the exit of the program let the action that runs come to
/// its end, for 500 ms at most. An action that has not started does not run. An
/// `emptyTrash()` stops at the next file. A copy, a move, a `pack()` and a `makeFromTemplate()` stop too,
/// and an incomplete entry goes away. A `moveAppLinksToTrash()` that still reads the
/// installed apps moves nothing.
class PHOSPHORSERVICEFILES_EXPORT FileActions : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FileActions)
    /// The absolute path of the folder. A change counts for later calls. The
    /// home folder is refused.
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)
    /// True when `undo()` has an action to take back. It changes with the end
    /// of an action, just before `finished()`.
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoActionChanged)
    /// The action that the next `undo()` takes back, or `NoAction`.
    Q_PROPERTY(PhosphorServiceFiles::FileAction undoAction READ undoAction NOTIFY undoActionChanged)

public:
    explicit FileActions(QObject* parent = nullptr);
    ~FileActions() override;

    [[nodiscard]] QString folder() const;
    void setFolder(const QString& folder);
    [[nodiscard]] bool canUndo() const;
    [[nodiscard]] FileAction undoAction() const;

    /// Makes an empty folder. When the name is taken, it gets the next free
    /// number: "New folder 2". A name that is too long gets shorter.
    Q_INVOKABLE quint64 makeFolder(const QString& baseName);
    /// Makes an empty file. The number goes before the extension.
    Q_INVOKABLE quint64 makeTextFile(const QString& baseName);
    /// Makes a file with the name and the content of a template (`TemplateList`). The name gets a number when
    /// it is taken. The result and the undo are those of `makeTextFile()`.
    ///
    /// `path` has the exact bytes, and `fileId` tells which file the user saw, as in `rename()`. A link, a folder and
    /// each other entry that is not a plain file give `NotSupported`. The file is new, so it has the present time and
    /// no right to execute. Its owner can write into it, and the others get no right that the template does not give
    /// them.
    ///
    /// The call has a thread of its own, and `transferProgress` and `cancel()` work as for `pack()`. It makes the whole
    /// file or nothing.
    Q_INVOKABLE quint64 makeFromTemplate(const QByteArray& path, const QString& fileId);
    /// Gives an entry a new name. `fileName` has the exact bytes of the old
    /// one. A name that is taken gives `Exists`. The same name is a success
    /// with no undo step.
    ///
    /// `fileId` is the role `fileId` of the row (`DesktopFolderModel::FileIdRole`): the
    /// file that the user saw. When the name has another file now, nothing changes, and
    /// the error is `ChangedSince`. Each model of the process then reads its folder
    /// again, and a new call can use the new id. An id that is empty or cannot be read is
    /// refused in the same way.
    Q_INVOKABLE quint64 rename(const QByteArray& fileName, const QString& fileId, const QString& newName);
    /// Gives several entries one name and a number, in the order of `fileNames`, as one
    /// action with one undo step: "Trip 1.png", "Trip 2.txt". `newName` is what the user
    /// typed. When it ends with the extension of the first entry, that part does not
    /// count. Each entry keeps its own extension, and a folder has none.
    ///
    /// The number only goes up, also over different extensions, and each entry gets the
    /// next one whose name is free. An entry that has exactly this name keeps it. The name
    /// that another entry of the list has at the start is never free. So no entry gets the
    /// old name of another one, and the numbers can have gaps. When each entry keeps its
    /// name, there is no undo step.
    ///
    /// When an entry is missing or a name has another file now, nothing changes. After that,
    /// an entry that fails is in `failures` and keeps its name, and the others go on.
    /// `cancel()` does not stop this action.
    Q_INVOKABLE quint64 renameAll(const QByteArrayList& fileNames, const QStringList& fileIds, const QString& newName);
    /// Makes a symbolic link to an entry, with its absolute path. The link gets
    /// a number like a new folder. A link to a link leads to that link.
    Q_INVOKABLE quint64 makeLink(const QByteArray& fileName, const QString& baseName);
    /// Moves entries to the trash, as one action with one undo step. An entry
    /// that fails does not stop the others. An entry is never copied to
    /// another disk. When its place has no trash, it stays (`NoTrash`).
    ///
    /// `fileIds` has the id of each entry, in the same order, as in `rename()`. An entry
    /// that is another file now fails with `ChangedSince`. When the two lists do not
    /// have the same length, each entry fails so.
    Q_INVOKABLE quint64 moveToTrash(const QByteArrayList& fileNames, const QStringList& fileIds);
    /// As `moveToTrash()`, but only for links to this app
    /// (`DesktopFolderModel::fileNamesOfApp()`). It takes no ids, because the content of
    /// the file decides, and not the file that the user saw. It reads each file again just
    /// before the move. An entry that is no link to the app now stays
    /// (`ChangedSince`), and so does each one when no installed app has the id. `appId` is as in `FileEntry::appIds`.
    Q_INVOKABLE quint64 moveAppLinksToTrash(const QByteArrayList& fileNames, const QString& appId);
    /// Lists what is in the trash of the user: that of the home, and that of
    /// each other disk that is mounted now. The result has the `count` for the
    /// question to the user, and the `size` when `isSizeKnown`. Its `id` is that
    /// of the list. A trash that cannot be read is in `failures` and not in the
    /// list. One on another disk that the user has no right to open, or a link in
    /// its place, is not in `failures`. Then only `isSizeKnown` is false. Only the
    /// newest list counts.
    Q_INVOKABLE quint64 listTrash();
    /// Deletes the entries of a list, and nothing that came later. It cannot be
    /// undone, so ask the user first. `listId` is the id of the `listTrash()`
    /// call. A list works once. Another id gives `UnknownList`, and nothing is
    /// deleted. It runs beside the other actions, so `finished()` can come
    /// after that of a later call. An entry that the library possibly put into the
    /// trash by mistake, such as after a fault of the disk, stays. It is in
    /// `failures` of each call, also after a restart. Another file manager can bring
    /// it back or delete it. An undo brings it back only when `moveToTrash()` had no
    /// failure for it.
    ///
    /// An entry that the undo of a "Replace" uses is the last one, and the call waits for the end of
    /// that undo. `cancel()` ends the wait. When the entry is in the trash after that, it stays with
    /// `UsedByUndo`.
    Q_INVOKABLE quint64 emptyTrash(quint64 listId);
    /// Copies files and folders of any place into `folder`, as one action with
    /// one undo step. `paths` has the exact bytes of absolute paths. A link is
    /// copied as a link. Each entry gets its name when its copy is complete, and
    /// an entry that fails leaves nothing. When a name is taken, `conflict()` asks,
    /// and the copy waits for `answer()`. What is in `folder` already gets a copy
    /// with a number. Each copy runs beside the other actions.
    Q_INVOKABLE quint64 copyHere(const QByteArrayList& paths);
    /// Copies entries of `folder` into another folder, in the same way.
    /// `targetFolder` has the exact bytes of its absolute path. The home
    /// folder is allowed as a target here, and so is a link to it in `copyInto()`.
    Q_INVOKABLE quint64 copyTo(const QByteArrayList& fileNames, const QByteArray& targetFolder);
    /// Copies entries of `folder` into a folder icon of `folder`, in the same way. `folderName` has the exact bytes of
    /// the name of the icon, and `folderId` is its role `fileId`. The icon can be a link to a folder. Both values are
    /// then those of the link.
    ///
    /// When the name has another entry at the start of the work, or when the id cannot be read, nothing changes, and
    /// the error is `ChangedSince` with no `failures`. Else the folder stays open, and each file goes only into that
    /// one, also when a link then gets another target. The README tells what comes after a change of the folder.
    Q_INVOKABLE quint64 copyInto(const QByteArrayList& fileNames, const QByteArray& folderName,
                                 const QString& folderId);
    /// As `copyInto()`, for files and folders of any place. `paths` is as in `copyHere()`.
    Q_INVOKABLE quint64 copyPathsInto(const QByteArrayList& paths, const QByteArray& folderName,
                                      const QString& folderId);
    /// Copies entries of `folder` in their place, with the next free number. It
    /// asks nothing.
    Q_INVOKABLE quint64 duplicate(const QByteArrayList& fileNames);
    /// Moves files and folders of any place into `folder`, as one action with one
    /// undo step. On one disk, this is a rename. To another disk, an entry is
    /// copied and written to the disk, and only then its source is removed. When
    /// the source changed or cannot go, it stays (`SourceKept`). An entry that is
    /// in `folder` already is in `skipped`.
    ///
    /// It takes no ids, because a drop of another program has only paths. So it moves
    /// what is at the path when its turn comes. For entries that the user sees in
    /// `folder`, use `moveTo()`.
    Q_INVOKABLE quint64 moveHere(const QByteArrayList& paths);
    /// Moves entries of `folder` into another folder, in the same way. See
    /// `copyTo()`. `fileIds` is as in `moveToTrash()`. An id counts until the entry has
    /// its new place, also while `conflict()` waits for an answer and during a copy to
    /// another disk.
    Q_INVOKABLE quint64 moveTo(const QByteArrayList& fileNames, const QStringList& fileIds,
                               const QByteArray& targetFolder);
    /// Moves entries of `folder` into a folder icon of `folder`. `fileIds` is as in `moveTo()`, and the icon as in
    /// `copyInto()`.
    Q_INVOKABLE quint64 moveInto(const QByteArrayList& fileNames, const QStringList& fileIds,
                                 const QByteArray& folderName, const QString& folderId);
    /// As `moveInto()`, for files and folders of any place. The call has a thread of its own, which looks at the paths
    /// a moment later, also when the call waits for earlier actions. It then moves only the files that it found.
    /// Another file at a path stays, with `ChangedSince`.
    Q_INVOKABLE quint64 movePathsInto(const QByteArrayList& paths, const QByteArray& folderName,
                                      const QString& folderId);
    /// Packs entries of `folder` into one new zip archive in `folder`, with one undo step. `baseName` is the whole
    /// name, such as "Projects.zip". When it is taken, the archive gets the next free number: "Projects 2.zip". The
    /// result has the name that it got in `fileNames`. `fileIds` is as in `moveToTrash()`. An empty list makes nothing.
    ///
    /// It is all or nothing. The archive gets its name when it is complete and on the disk. An entry that cannot be
    /// packed, and a file that changes while it is read, end the call with no archive. `failures` then has one
    /// failure. Its `fileName` is the entry of the call, or `baseName` when the fault is about the archive itself.
    /// A wrong `baseName` and a folder that cannot be used give no failure, only `error` and `nameError` of the result.
    ///
    /// A link goes in as a link, and its target can have the name of the user in it. A program keeps its right to
    /// execute, and the archive has no owner. An undo moves the archive to the trash, or leaves it alone when another
    /// program changed it.
    Q_INVOKABLE quint64 pack(const QByteArrayList& fileNames, const QStringList& fileIds, const QString& baseName);
    /// Answers a `conflict()`. `question` is `FileConflict::question`, and each
    /// one takes one answer. A value that is no answer does nothing, and the
    /// question stays. With `forAll`, the answer counts for each later entry
    /// of the same call too.
    Q_INVOKABLE void answer(quint64 question, PhosphorServiceFiles::FileConflictAnswer answer, bool forAll = false);
    /// Stops a `listTrash()`, an `emptyTrash()` at the next file, a copy, a move, a `pack()`, a
    /// `makeFromTemplate()` or the undo of a move, also one that waits for an answer. It then ends with
    /// `Canceled`, when an entry was still to do. What is deleted stays deleted, and an entry
    /// with a complete copy keeps it. The source of a move then stays too, with `SourceKept`,
    /// when its removal did not begin. A move of only this entry ends with `SourceKept`, and
    /// not with `Canceled`. It does nothing for another action.
    Q_INVOKABLE void cancel(quint64 id);
    /// Takes back the last action that is not undone, also one of a call that
    /// still waits. A copy or a move counts from its `finished()` on. 50 actions can
    /// be undone. It works in the folder of that action. An undo that fails leaves the
    /// entry as it is, and its action cannot be undone again. After a `cancel()`, the
    /// entries of a copy or a move that did not go back can be undone again. When another program takes the name of the
    /// entry during the undo, the entry can have another name after the failure, and `FileActionResult::fileName` tells
    /// it. The undo of a new file, of a copy or of a `pack()` moves the entries to the trash. That of a move moves
    /// them back.
    Q_INVOKABLE quint64 undo();

Q_SIGNALS:
    void folderChanged();
    void undoActionChanged();
    /// How many entries an action is done with. The first signal of a call has
    /// `done` = 0. Signals are joined, so there are 10 in a second at most, and
    /// a last one with the end.
    void progress(quint64 id, quint64 done, quint64 total);
    /// How far a copy, a move, a `pack()` or a `makeFromTemplate()` is, as often as `progress()`.
    /// One more signal can come at once, with the first `firstNewName`.
    void transferProgress(const PhosphorServiceFiles::FileTransferProgress& progress);
    /// A name is taken, and the call waits for `answer()` or `cancel()`.
    void conflict(const PhosphorServiceFiles::FileConflict& conflict);
    void finished(const PhosphorServiceFiles::FileActionResult& result);

private:
    struct Queue;

    /// What only some actions have.
    struct Extra;
    quint64 start(FileAction action, const QByteArrayList& entries, const QString& name, const Extra& extra);
    quint64 start(FileAction action, const QByteArrayList& entries, const QString& name);
    quint64 startClean(FileAction action, quint64 listId);
    quint64 startTransfer(TransferRequest request);
    void startCleaner();

    std::unique_ptr<Queue> m_queue;
    QString m_folder;
    FileAction m_undoAction = FileAction::NoAction;
};

} // namespace PhosphorServiceFiles
