// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/FileOpener.h>

#include "fileopenworker.h"
#include "workerthreads.h"

#include <atomic>
#include <utility>

namespace PhosphorServiceFiles {

struct FileOpener::Queue
{
    std::shared_ptr<std::atomic<bool>> canceled = std::make_shared<std::atomic<bool>>(false);
    /// Lives in `thread`, and is deleted there.
    FileOpenWorker* worker = new FileOpenWorker(canceled);
    WorkerThread thread{worker, QStringLiteral("file-opener"), canceled};
    quint64 lastId = 0;
};

struct FileOpener::Call : FileOpenRequest
{
};

FileOpener::FileOpener(QObject* parent)
    : QObject(parent)
    , m_queue(std::make_unique<Queue>())
{
    connect(m_queue->worker, &FileOpenWorker::finished, this, &FileOpener::finished);
}

FileOpener::~FileOpener() = default;

QString FileOpener::folder() const
{
    return m_folder;
}

void FileOpener::setFolder(const QString& folder)
{
    if (folder == m_folder) {
        return;
    }
    m_folder = folder;
    Q_EMIT folderChanged();
}

QString FileOpener::approvalStore() const
{
    return m_approvalStore;
}

void FileOpener::setApprovalStore(const QString& path)
{
    if (path == m_approvalStore) {
        return;
    }
    m_approvalStore = path;
    Q_EMIT approvalStoreChanged();
}

QStringList FileOpener::terminalCommand() const
{
    return m_terminalCommand;
}

void FileOpener::setTerminalCommand(const QStringList& command)
{
    if (command == m_terminalCommand) {
        return;
    }
    m_terminalCommand = command;
    Q_EMIT terminalCommandChanged();
}

QStringList FileOpener::removedVariables() const
{
    return m_removedVariables;
}

void FileOpener::setRemovedVariables(const QStringList& names)
{
    if (names == m_removedVariables) {
        return;
    }
    m_removedVariables = names;
    Q_EMIT removedVariablesChanged();
}

quint64 FileOpener::open(const QByteArrayList& fileNames, const QString& appId, const QString& activationToken)
{
    Call call;
    call.operation = Operation::Open;
    call.fileNames = fileNames;
    call.appId = appId;
    call.link.activationToken = activationToken;
    return start(std::move(call));
}

quint64 FileOpener::openAddress(const QString& address, const QString& fallbackType, const QString& activationToken)
{
    Call call;
    call.operation = Operation::OpenAddress;
    call.address = address;
    call.mimeType = fallbackType;
    call.link.activationToken = activationToken;
    return start(std::move(call));
}

quint64 FileOpener::openFolder(const QString& activationToken)
{
    Call call;
    call.operation = Operation::OpenFolder;
    call.link.activationToken = activationToken;
    return start(std::move(call));
}

quint64 FileOpener::showInFolder(const QByteArray& fileName, const QString& activationToken)
{
    Call call;
    call.operation = Operation::ShowInFolder;
    call.fileNames = {fileName};
    call.showTimeout = m_showTimeout;
    call.link.activationToken = activationToken;
    return start(std::move(call));
}

quint64 FileOpener::showOriginal(const QByteArray& fileName, const QString& activationToken)
{
    Call call;
    call.operation = Operation::ShowInFolder;
    call.fileNames = {fileName};
    call.isForOriginal = true;
    call.showTimeout = m_showTimeout;
    call.link.activationToken = activationToken;
    return start(std::move(call));
}

void FileOpener::setShowTimeout(std::chrono::milliseconds timeout)
{
    m_showTimeout = timeout;
}

quint64 FileOpener::listApps(const QByteArrayList& fileNames)
{
    Call call;
    call.operation = Operation::ListApps;
    call.fileNames = fileNames;
    return start(std::move(call));
}

quint64 FileOpener::setDefaultApp(const QString& mimeType, const QString& appId)
{
    Call call;
    call.operation = Operation::SetDefaultApp;
    call.mimeType = mimeType;
    call.appId = appId;
    return start(std::move(call));
}

quint64 FileOpener::start(Call call)
{
    call.id = ++m_queue->lastId;
    call.link.folder = m_folder;
    call.link.approvalStore = m_approvalStore;
    call.link.context.terminalCommand = m_terminalCommand;
    call.link.context.removedVariables = m_removedVariables;
    readEnvironment(call.link);
    call.mimeApps = mimeAppsPlacesFromEnvironment();
    const quint64 id = call.id;
    QMetaObject::invokeMethod(
        m_queue->worker,
        [worker = m_queue->worker, request = std::move(call)] {
            worker->run(request);
        },
        Qt::QueuedConnection);
    return id;
}

} // namespace PhosphorServiceFiles
