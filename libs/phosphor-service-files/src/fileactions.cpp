// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/FileActions.h>

#include "actionworker.h"
#include "trashcleaner.h"
#include "workerthreads.h"

#include <QDir>
#include <QHash>
#include <QSet>

#include <atomic>
#include <utility>

namespace PhosphorServiceFiles {

namespace {

/// One count for all objects of the process. So the id of a list of another
/// object cannot be that of an own list.
quint64 nextId()
{
    static std::atomic<quint64> s_last = 0;
    return ++s_last;
}

} // namespace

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

    ~Queue()
    {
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
                if (std::exchange(m_undoAction, nextUndo) != nextUndo) {
                    Q_EMIT undoActionChanged();
                }
                Q_EMIT finished(result);
            });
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

quint64 FileActions::rename(const QByteArray& fileName, const QString& newName)
{
    return start(FileAction::Rename, {fileName}, newName);
}

quint64 FileActions::makeLink(const QByteArray& fileName, const QString& baseName)
{
    return start(FileAction::MakeLink, {fileName}, baseName);
}

quint64 FileActions::moveToTrash(const QByteArrayList& fileNames)
{
    QByteArrayList names;
    QSet<QByteArray> known;
    for (const QByteArray& name : fileNames) {
        if (!known.contains(name)) {
            known.insert(name);
            names.append(name);
        }
    }
    return start(FileAction::MoveToTrash, names, {});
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
    const CleanRequest request{nextId(), action, readTrashEnvironment(), listId, stop};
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
}

quint64 FileActions::undo()
{
    return start(FileAction::NoAction, {}, {});
}

quint64 FileActions::start(FileAction action, const QByteArrayList& entries, const QString& name)
{
    // The environment is read here and not in the worker, because the program
    // can change it.
    ActionRequest request{.id = nextId(),
                          .action = action,
                          .isUndo = action == FileAction::NoAction,
                          .folder = m_folder,
                          .home = QDir::homePath(),
                          .trash = readTrashEnvironment(),
                          .entries = entries,
                          .name = name};
    const quint64 id = request.id;
    QMetaObject::invokeMethod(
        m_queue->worker,
        [worker = m_queue->worker, request = std::move(request)] {
            worker->run(request);
        },
        Qt::QueuedConnection);
    return id;
}

} // namespace PhosphorServiceFiles
