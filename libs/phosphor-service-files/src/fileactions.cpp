// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/FileActions.h>

#include "actionworker.h"
#include "workerthreads.h"

#include <QDir>

#include <atomic>
#include <utility>

namespace PhosphorServiceFiles {

struct FileActions::Queue
{
    std::shared_ptr<std::atomic<bool>> canceled = std::make_shared<std::atomic<bool>>(false);
    /// Lives in `thread`, and is deleted there.
    ActionWorker* worker = new ActionWorker(canceled);
    WorkerThread thread{worker, QStringLiteral("file-actions"), canceled};
    quint64 lastId = 0;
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
    return start(FileAction::Rename, fileName, newName);
}

quint64 FileActions::makeLink(const QByteArray& fileName, const QString& baseName)
{
    return start(FileAction::MakeLink, fileName, baseName);
}

quint64 FileActions::undo()
{
    return start(FileAction::NoAction, {}, {});
}

quint64 FileActions::start(FileAction action, const QByteArray& entry, const QString& name)
{
    // The environment is read here and not in the worker, because the program
    // can change it.
    ActionRequest request{.id = ++m_queue->lastId,
                          .action = action,
                          .isUndo = action == FileAction::NoAction,
                          .folder = m_folder,
                          .home = QDir::homePath(),
                          .entry = entry,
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
