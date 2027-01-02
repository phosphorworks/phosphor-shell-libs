// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/ClipboardFiles.h>
#include <PhosphorServiceFiles/FileClipboard.h>

#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QPointer>
#include <QSet>
#include <QUuid>

#include <expected>
#include <optional>
#include <utility>

Q_LOGGING_CATEGORY(lcFileClipboard, "phosphor.service.files.clipboard")

namespace PhosphorServiceFiles {

namespace {

/// Tells that a content is the one of this object, and not the same files of another one.
const QString kOwnFormat = QStringLiteral("application/x-phosphor-files");

using Files = std::expected<ClipboardFiles, FilePasteError>;

/// For the log, with no text of the other program.
const char* reasonOf(FilePasteError error)
{
    switch (error) {
    case FilePasteError::NotLocal:
        return "one is not on this computer";
    case FilePasteError::TooLarge:
        return "there are too many";
    default:
        return "the list is not valid";
    }
}

/// A paste of a cut.
struct Paste
{
    quint64 id = 0;
    /// What the move got: names of `Taken`, or paths.
    QByteArrayList entries;
};

/// The entries that the last `cut()` or `copy()` took. The clipboard has them when it
/// gives `token` and `files` back.
struct Taken
{
    QByteArray token;
    ClipboardFiles files;
    QByteArray folder;
    /// Of `files`, but the ones that are not to be pasted any more.
    QByteArrayList names;
    /// Only for a cut.
    QStringList ids;
    bool isCut = false;
    /// Its paste has no result yet. It stays used when the same content comes back.
    std::optional<Paste> paste = std::nullopt;
    /// `names` changed, and the clipboard did not have it at that moment.
    bool isOld = false;
};

/// The entries of a move that are still at their place, so that a second try makes sense.
QByteArrayList stayed(const Paste& paste, const FileActionResult& result)
{
    if (result.error != FileActionError::NoError && result.failures.isEmpty()) {
        return paste.entries; // it did not begin
    }
    QSet<QByteArray> left(result.skipped.cbegin(), result.skipped.cend());
    for (const FileActionFailure& failure : result.failures) {
        // With ChangedSince, another file can be at the name, and nobody cut that one.
        const bool isOver =
            failure.error == FileActionError::SourceMissing || failure.error == FileActionError::ChangedSince;
        if (failure.outcome == FileOutcome::Unchanged && !failure.hasHiddenCopy && !isOver) {
            left.insert(failure.fileName);
        }
    }
    // The entries have their turn in this order, and a cancel fails the one at that moment.
    const bool isStopped = result.error == FileActionError::Canceled;
    const qsizetype stop = isStopped ? paste.entries.indexOf(result.failures.constLast().fileName) : -1;
    QByteArrayList list;
    for (qsizetype i = 0; i < paste.entries.size(); ++i) {
        if (left.contains(paste.entries[i]) || (stop >= 0 && i > stop)) {
            list.append(paste.entries[i]);
        }
    }
    return list;
}

} // namespace

struct FileClipboard::State
{
    QPointer<FileActions> actions;

    /// The present content of the clipboard.
    quint64 number = 0;
    bool hasContents = false;
    Files files = std::unexpected(FilePasteError::NoFiles);
    /// It is the one of `taken`.
    bool isOwn = false;
    /// It is a cut of another program, and its paste is done or runs.
    bool isUsed = false;
    /// The paste of it.
    Paste paste;

    /// The start of each token of this object.
    const QByteArray mark = QUuid::createUuid().toByteArray(QUuid::WithoutBraces) + ':';
    quint64 lastToken = 0;
    std::optional<Taken> taken;

    [[nodiscard]] QByteArray folder() const
    {
        const QString path = actions ? actions->folder() : QString();
        return path.isEmpty() ? QByteArray() : QFile::encodeName(QDir::cleanPath(path));
    }
    [[nodiscard]] FilePasteError problem() const
    {
        if (folder().isEmpty()) {
            return FilePasteError::NoFolder;
        }
        if (!files) {
            return files.error();
        }
        return isUsed || (isOwn && taken->paste) ? FilePasteError::CutIsUsed : FilePasteError::NoError;
    }
    [[nodiscard]] bool showsCut() const
    {
        return isOwn && taken->isCut && !taken->paste;
    }
    /// Until the next content comes. The old one must not be pasted in the meantime.
    void forgetContents()
    {
        files = std::unexpected(FilePasteError::NoFiles);
        isOwn = false;
        isUsed = false;
        paste = {};
    }
};

FileClipboard::FileClipboard(QObject* parent)
    : QObject(parent)
    , d(std::make_unique<State>())
{
}

FileClipboard::~FileClipboard() = default;

FileActions* FileClipboard::actions() const
{
    return d->actions;
}

void FileClipboard::setActions(FileActions* actions)
{
    if (d->actions == actions) {
        return;
    }
    if (d->actions) {
        d->actions->disconnect(this);
    }
    d->actions = actions;
    // A paste that ends while its actions are not here stays used.
    if (actions) {
        connect(actions, &FileActions::finished, this, &FileClipboard::follow);
        connect(actions, &FileActions::folderChanged, this, &FileClipboard::checkFolder);
        connect(actions, &QObject::destroyed, this, [this] {
            checkFolder();
            Q_EMIT actionsChanged();
        });
    }
    checkFolder();
    Q_EMIT actionsChanged();
}

bool FileClipboard::canPaste() const
{
    return d->problem() == FilePasteError::NoError;
}

QByteArrayList FileClipboard::cutNames() const
{
    return d->showsCut() ? d->taken->names : QByteArrayList();
}

QStringList FileClipboard::cutIds() const
{
    return d->showsCut() ? d->taken->ids : QStringList();
}

QStringList FileClipboard::formats()
{
    return clipboardFileFormats() << kOwnFormat;
}

void FileClipboard::setContents(quint64 number, const QVariantMap& contents)
{
    if (number < d->number || (number == d->number && d->hasContents)) {
        return; // it is old, or it can be used already
    }
    d->number = number;
    ClipboardContents bytes;
    for (auto it = contents.cbegin(); it != contents.cend(); ++it) {
        bytes.insert(it.key(), it->toByteArray());
    }
    d->hasContents = !contents.isEmpty();
    d->forgetContents();
    d->files = readClipboardFiles(bytes);
    const QByteArray token = bytes.value(kOwnFormat);
    // Each program can give the token with other files.
    d->isOwn = d->files && d->taken && token == d->taken->token && *d->files == d->taken->files;
    if (d->isOwn && d->taken->isOld) {
        offer(true);
    } else if (!d->isOwn && d->files && d->files->isCut && token.startsWith(d->mark)) {
        // An old cut of this object. Its ids are gone, so it moves nothing.
        d->files = std::unexpected(FilePasteError::NoFiles);
    } else if (!d->files && d->files.error() != FilePasteError::NoFiles) {
        qCWarning(lcFileClipboard) << "The files on the clipboard cannot be pasted:" << reasonOf(d->files.error());
    }
    Q_EMIT changed();
}

bool FileClipboard::cut(const QByteArrayList& fileNames, const QStringList& fileIds)
{
    return fileNames.size() == fileIds.size() && take(fileNames, fileIds, true);
}

bool FileClipboard::copy(const QByteArrayList& fileNames)
{
    return take(fileNames, {}, false);
}

bool FileClipboard::take(const QByteArrayList& fileNames, const QStringList& fileIds, bool isCut)
{
    const QByteArray folder = d->folder();
    if (folder.isEmpty()) {
        return false;
    }
    ClipboardFiles files{{}, isCut};
    for (const QByteArray& name : fileNames) {
        if (name.contains('/')) {
            return false;
        }
        files.paths.append(folder + '/' + name);
    }
    if (writeClipboardFiles(files).isEmpty()) {
        return false;
    }
    d->taken = Taken{.token = {}, .files = {}, .folder = folder, .names = fileNames, .ids = fileIds, .isCut = isCut};
    offer(false);
    Q_EMIT changed();
    return true;
}

/// Gives the clipboard what is in `taken` now. It has the content of this object, or the
/// user wants it to.
void FileClipboard::offer(bool isUpdate)
{
    d->forgetContents();
    d->hasContents = true; // the present content is over, also when its bytes come late
    QVariantMap contents;
    if (d->taken && !d->taken->names.isEmpty()) {
        d->taken->token = d->mark + QByteArray::number(++d->lastToken);
        ClipboardFiles files{{}, d->taken->isCut};
        for (const QByteArray& name : std::as_const(d->taken->names)) {
            files.paths.append(d->taken->folder + '/' + name);
        }
        d->taken->isOld = false;
        d->taken->files = files;
        const ClipboardContents bytes = writeClipboardFiles(files);
        for (auto it = bytes.cbegin(); it != bytes.cend(); ++it) {
            contents.insert(it.key(), *it);
        }
        contents.insert(kOwnFormat, d->taken->token);
    } else {
        d->taken.reset();
    }
    Q_EMIT offered(contents, isUpdate);
}

/// After a change of `taken`. A content of another program stays on the clipboard.
void FileClipboard::offerAgain()
{
    if (d->isOwn) {
        offer(true);
    } else {
        d->taken->isOld = true;
    }
}

FilePaste FileClipboard::paste()
{
    if (const FilePasteError problem = d->problem(); problem != FilePasteError::NoError) {
        return {0, problem};
    }
    const QByteArrayList paths = d->files->paths;
    if (!d->files->isCut) {
        return {.id = d->actions->copyHere(paths), .entries = paths};
    }
    if (d->isOwn) {
        // The files are in the folder already, so the cut is only over.
        d->taken.reset();
        offer(true);
        Q_EMIT changed();
        return {};
    }
    return used(d->actions->moveHere(paths), paths);
}

FilePaste FileClipboard::pasteInto(const QByteArray& folderName, const QString& folderId)
{
    if (folderName.isEmpty()) {
        return {0, FilePasteError::NoFolder};
    }
    if (const FilePasteError problem = d->problem(); problem != FilePasteError::NoError) {
        return {0, problem};
    }
    FileActions& actions = *d->actions;
    const QByteArrayList entries = d->isOwn ? d->taken->names : d->files->paths;
    if (!d->files->isCut) {
        return {.id = d->isOwn ? actions.copyInto(entries, folderName, folderId)
                               : actions.copyPathsInto(entries, folderName, folderId),
                .entries = entries};
    }
    return used(d->isOwn ? actions.moveInto(entries, d->taken->ids, folderName, folderId)
                         : actions.movePathsInto(entries, folderName, folderId),
                entries);
}

/// The present cut is used by this move.
FilePaste FileClipboard::used(quint64 id, const QByteArrayList& entries)
{
    if (d->isOwn) {
        d->taken->paste = Paste{id, entries};
    } else {
        d->paste = Paste{id, entries};
        d->isUsed = true;
    }
    Q_EMIT changed();
    return {.id = id, .isMove = true, .entries = entries};
}

void FileClipboard::follow(const FileActionResult& result)
{
    if (d->paste.id == result.id) {
        d->files->paths = stayed(d->paste, result);
        d->isUsed = d->files->paths.isEmpty();
        d->paste = {};
        Q_EMIT changed();
    } else if (d->taken && d->taken->paste && d->taken->paste->id == result.id) {
        const QByteArrayList left = stayed(*d->taken->paste, result);
        QSet<QByteArray> gone(d->taken->names.cbegin(), d->taken->names.cend());
        gone.subtract(QSet<QByteArray>(left.cbegin(), left.cend()));
        d->taken->paste.reset();
        dropTaken(gone);
        offerAgain(); // other programs must not see the files that are gone
        Q_EMIT changed();
    } else {
        dropCut(result);
    }
}

/// True when an entry of the cut went out.
bool FileClipboard::dropTaken(const QSet<QByteArray>& gone)
{
    QByteArrayList names;
    QStringList ids;
    for (qsizetype i = 0; i < d->taken->names.size(); ++i) {
        if (!gone.contains(d->taken->names[i])) {
            names.append(d->taken->names[i]);
            ids.append(d->taken->ids[i]);
        }
    }
    const bool isLess = names.size() < d->taken->names.size();
    d->taken->names = names;
    d->taken->ids = ids;
    return isLess;
}

/// A cut file with a new name, or in the trash, does not wait for a paste any more.
void FileClipboard::dropCut(const FileActionResult& result)
{
    if (!d->taken || !d->taken->isCut) {
        return;
    }
    QSet<QByteArray> gone;
    if (result.action == FileAction::MoveToTrash && !result.isUndo) {
        gone = QSet<QByteArray>(result.fileNames.cbegin(), result.fileNames.cend());
    } else if (result.action == FileAction::Rename) {
        // Not the ids, because hard links have the same one.
        for (qsizetype i = 0; i < result.oldNames.size(); ++i) {
            const QByteArray name = result.fileNames.isEmpty() ? result.fileName : result.fileNames.value(i);
            if (name != result.oldNames[i]) {
                gone.insert(result.oldNames[i]);
            }
        }
    }
    if (!dropTaken(gone)) {
        return;
    }
    // The end of a paste offers the rest itself.
    if (!d->taken->paste) {
        offerAgain();
    }
    Q_EMIT changed();
}

/// The names of a cut or a copy count only in their folder.
void FileClipboard::checkFolder()
{
    if (d->taken && d->taken->folder != d->folder()) {
        if (d->taken->isCut) {
            d->taken->names.clear();
            d->taken->ids.clear();
            offerAgain();
        } else {
            // The clipboard keeps the copy, as one with only paths.
            d->taken.reset();
            d->isOwn = false;
        }
    }
    Q_EMIT changed();
}

} // namespace PhosphorServiceFiles
