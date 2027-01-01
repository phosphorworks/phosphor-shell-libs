// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/FileActions.h>

#include "actionids.h"
#include "actionworker.h"
#include "desktopfile.h"
#include "knownids.h"
#include "stalefolders.h"
#include "systemapps.h"
#include "transferjobs.h"
#include "trashcleaner.h"
#include "workerthreads.h"

#include <QDir>
#include <QHash>
#include <QSet>

#include <algorithm>
#include <atomic>
#include <optional>
#include <utility>

namespace PhosphorServiceFiles {

quint64 nextActionId()
{
    static std::atomic<quint64> s_last = 0;
    return ++s_last;
}

namespace {

/// Each entry once.
QByteArrayList unique(const QByteArrayList& entries)
{
    QByteArrayList list;
    QSet<QByteArray> known;
    for (const QByteArray& entry : entries) {
        if (!known.contains(entry)) {
            known.insert(entry);
            list.append(entry);
        }
    }
    return list;
}

/// The view showed another file than the action found, or one that is gone.
bool isViewStale(const FileActionResult& result)
{
    const auto isStale = [](FileActionError error) {
        return error == FileActionError::ChangedSince || error == FileActionError::SourceMissing
            || error == FileActionError::SourceKept;
    };
    return isStale(result.error) || std::ranges::any_of(result.failures, isStale, &FileActionFailure::error);
}

} // namespace

struct FileActions::Extra
{
    std::optional<KnownIds> ids = {};
    std::optional<QString> appId = {};
    bool isNumbered = false;
};

struct FileActions::Queue
{
    std::shared_ptr<std::atomic<bool>> canceled = std::make_shared<std::atomic<bool>>(false);
    /// Lives in `thread`, and is deleted there.
    ActionWorker* worker = new ActionWorker(canceled);
    WorkerThread thread{worker, QStringLiteral("file-actions"), canceled};

    /// It has a thread of its own, made by the first `listTrash()`.
    TrashCleaner* cleaner = nullptr;
    std::unique_ptr<WorkerThread> cleanerThread;
    /// The calls of `listTrash()` and `emptyTrash()` that have not ended.
    QHash<quint64, std::shared_ptr<std::atomic<bool>>> cleans;

    TransferJobs transfers;

    ~Queue()
    {
        transfers.stop();
        if (cleanerThread) {
            cleanerThread->stop();
        }
        thread.stop();
    }
};

FileActions::FileActions(QObject* parent)
    : QObject(parent)
    , m_queue(std::make_unique<Queue>())
{
    connect(m_queue->worker, &ActionWorker::finished, this,
            [this](const FileActionResult& result, FileAction nextUndo) {
                m_queue->transfers.forget(result.id);
                if (std::exchange(m_undoAction, nextUndo) != nextUndo) {
                    Q_EMIT undoActionChanged();
                }
                const bool isStale = isViewStale(result);
                Q_EMIT finished(result);
                // Last and with no member, because a slot of a model or of `finished()` can delete this object.
                if (isStale) {
                    Q_EMIT StaleFolders::shared().found();
                }
            });
    connect(m_queue->worker, &ActionWorker::transferReady, &m_queue->transfers, &TransferJobs::start);
    connect(m_queue->worker, &ActionWorker::undoReady, &m_queue->transfers, &TransferJobs::startUndo);
    connect(&m_queue->transfers, &TransferJobs::conflict, this, &FileActions::conflict);
    connect(&m_queue->transfers, &TransferJobs::progress, this, &FileActions::transferProgress);
    // The undo steps are with the other actions, so the end goes through there.
    connect(&m_queue->transfers, &TransferJobs::ended, m_queue->worker, &ActionWorker::endTransfer);
}

FileActions::~FileActions() = default;

QString FileActions::folder() const
{
    return m_folder;
}

void FileActions::setFolder(const QString& folder)
{
    if (folder == m_folder) {
        return;
    }
    m_folder = folder;
    Q_EMIT folderChanged();
}

bool FileActions::canUndo() const
{
    return m_undoAction != FileAction::NoAction;
}

FileAction FileActions::undoAction() const
{
    return m_undoAction;
}

quint64 FileActions::makeFolder(const QString& baseName)
{
    return start(FileAction::NewFolder, {}, baseName);
}

quint64 FileActions::makeTextFile(const QString& baseName)
{
    return start(FileAction::NewTextFile, {}, baseName);
}

quint64 FileActions::makeFromTemplate(const QByteArray& path, const QString& fileId)
{
    TransferRequest request;
    request.action = FileAction::NewTextFile;
    request.entries = {path};
    request.arePaths = true;
    request.ids = knownIds({path}, {fileId});
    return startTransfer(std::move(request));
}

quint64 FileActions::rename(const QByteArray& fileName, const QString& fileId, const QString& newName)
{
    return start(FileAction::Rename, {fileName}, newName, {.ids = knownIds({fileName}, {fileId})});
}

quint64 FileActions::renameAll(const QByteArrayList& fileNames, const QStringList& fileIds, const QString& newName)
{
    return start(FileAction::Rename, unique(fileNames), newName,
                 {.ids = knownIds(fileNames, fileIds), .isNumbered = true});
}

quint64 FileActions::makeLink(const QByteArray& fileName, const QString& baseName)
{
    return start(FileAction::MakeLink, {fileName}, baseName);
}

quint64 FileActions::moveToTrash(const QByteArrayList& fileNames, const QStringList& fileIds)
{
    return start(FileAction::MoveToTrash, unique(fileNames), {}, {.ids = knownIds(fileNames, fileIds)});
}

quint64 FileActions::moveAppLinksToTrash(const QByteArrayList& fileNames, const QString& appId)
{
    return start(FileAction::MoveToTrash, unique(fileNames), {}, {.appId = appId});
}

quint64 FileActions::copyHere(const QByteArrayList& paths)
{
    TransferRequest request;
    request.entries = paths;
    request.arePaths = true;
    return startTransfer(std::move(request));
}

quint64 FileActions::copyTo(const QByteArrayList& fileNames, const QByteArray& targetFolder)
{
    TransferRequest request;
    request.entries = fileNames;
    request.target = targetFolder;
    return startTransfer(std::move(request));
}

quint64 FileActions::duplicate(const QByteArrayList& fileNames)
{
    TransferRequest request;
    request.action = FileAction::Duplicate;
    request.entries = fileNames;
    return startTransfer(std::move(request));
}

quint64 FileActions::moveHere(const QByteArrayList& paths)
{
    TransferRequest request;
    request.action = FileAction::Move;
    request.entries = paths;
    request.arePaths = true;
    return startTransfer(std::move(request));
}

quint64 FileActions::moveTo(const QByteArrayList& fileNames, const QStringList& fileIds, const QByteArray& targetFolder)
{
    TransferRequest request;
    request.action = FileAction::Move;
    request.entries = fileNames;
    request.ids = knownIds(fileNames, fileIds);
    request.target = targetFolder;
    return startTransfer(std::move(request));
}

quint64 FileActions::copyInto(const QByteArrayList& fileNames, const QByteArray& folderName, const QString& folderId)
{
    TransferRequest request;
    request.entries = fileNames;
    request.icon = {folderName, nodeIdFromText(folderId)};
    return startTransfer(std::move(request));
}

quint64 FileActions::copyPathsInto(const QByteArrayList& paths, const QByteArray& folderName, const QString& folderId)
{
    TransferRequest request;
    request.entries = paths;
    request.arePaths = true;
    request.icon = {folderName, nodeIdFromText(folderId)};
    return startTransfer(std::move(request));
}

quint64 FileActions::moveInto(const QByteArrayList& fileNames, const QStringList& fileIds, const QByteArray& folderName,
                              const QString& folderId)
{
    TransferRequest request;
    request.action = FileAction::Move;
    request.entries = fileNames;
    request.ids = knownIds(fileNames, fileIds);
    request.icon = {folderName, nodeIdFromText(folderId)};
    return startTransfer(std::move(request));
}

quint64 FileActions::movePathsInto(const QByteArrayList& paths, const QByteArray& folderName, const QString& folderId)
{
    TransferRequest request;
    request.action = FileAction::Move;
    request.entries = paths;
    request.arePaths = true;
    request.findsIds = true;
    request.icon = {folderName, nodeIdFromText(folderId)};
    return startTransfer(std::move(request));
}

quint64 FileActions::pack(const QByteArrayList& fileNames, const QStringList& fileIds, const QString& baseName)
{
    TransferRequest request;
    request.action = FileAction::Pack;
    request.entries = fileNames;
    request.ids = knownIds(fileNames, fileIds);
    request.name = baseName;
    return startTransfer(std::move(request));
}

void FileActions::answer(quint64 question, FileConflictAnswer answer, bool forAll)
{
    m_queue->transfers.answer(question, answer, forAll);
}

quint64 FileActions::startTransfer(TransferRequest request)
{
    const quint64 id = nextActionId();
    request.id = id;
    request.folder = m_folder;
    request.home = QDir::homePath();
    request.trash = readTrashEnvironment();
    request.entries = unique(request.entries);
    m_queue->transfers.add(std::move(request));
    // The earlier actions come first, so that a copy finds what they made.
    QMetaObject::invokeMethod(
        m_queue->worker,
        [worker = m_queue->worker, id] {
            worker->passTransfer(id);
        },
        Qt::QueuedConnection);
    return id;
}

quint64 FileActions::listTrash()
{
    return startClean(FileAction::ListTrash, 0);
}

quint64 FileActions::emptyTrash(quint64 listId)
{
    return startClean(FileAction::EmptyTrash, listId);
}

quint64 FileActions::startClean(FileAction action, quint64 listId)
{
    startCleaner();
    const auto stop = std::make_shared<std::atomic<bool>>(false);
    const CleanRequest request{nextActionId(), action, readTrashEnvironment(), listId, stop};
    m_queue->cleans.insert(request.id, stop);
    // The earlier actions come first, so that the list has what they move to
    // the trash.
    QMetaObject::invokeMethod(
        m_queue->worker,
        [worker = m_queue->worker, request] {
            worker->passOn(request);
        },
        Qt::QueuedConnection);
    return request.id;
}

void FileActions::startCleaner()
{
    if (m_queue->cleaner) {
        return;
    }
    m_queue->cleaner = new TrashCleaner(m_queue->canceled);
    connect(m_queue->worker, &ActionWorker::cleanReady, m_queue->cleaner, &TrashCleaner::run);
    connect(m_queue->cleaner, &TrashCleaner::progress, this, &FileActions::progress);
    connect(m_queue->cleaner, &TrashCleaner::finished, this, [this](const FileActionResult& result) {
        m_queue->cleans.remove(result.id);
        Q_EMIT finished(result);
    });
    m_queue->cleanerThread =
        std::make_unique<WorkerThread>(m_queue->cleaner, QStringLiteral("empty-trash"), m_queue->canceled);
}

void FileActions::cancel(quint64 id)
{
    if (const auto stop = m_queue->cleans.value(id)) {
        *stop = true;
    }
    m_queue->transfers.cancel(id);
}

quint64 FileActions::undo()
{
    return start(FileAction::NoAction, {}, {});
}

quint64 FileActions::start(FileAction action, const QByteArrayList& entries, const QString& name)
{
    return start(action, entries, name, Extra{});
}

quint64 FileActions::start(FileAction action, const QByteArrayList& entries, const QString& name, const Extra& extra)
{
    // The environment is read here and not in the worker, because the program
    // can change it.
    ActionRequest request{.id = nextActionId(),
                          .action = action,
                          .isUndo = action == FileAction::NoAction,
                          .folder = m_folder,
                          .home = QDir::homePath(),
                          .trash = readTrashEnvironment(),
                          .entries = entries,
                          .name = name,
                          .ids = extra.ids,
                          .isNumbered = extra.isNumbered};
    if (extra.appId) {
        request.onlyLinksTo = AppFilter{extra.appId->toUtf8(), appFoldersFromEnvironment(), desktopFileLanguages()};
    }
    const quint64 id = request.id;
    if (request.isUndo) {
        m_queue->transfers.expectUndo(id);
    }
    QMetaObject::invokeMethod(
        m_queue->worker,
        [worker = m_queue->worker, request = std::move(request)] {
            worker->run(request);
        },
        Qt::QueuedConnection);
    return id;
}

} // namespace PhosphorServiceFiles
