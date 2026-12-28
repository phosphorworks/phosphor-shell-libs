// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/AppLinks.h>

#include "applinkworker.h"
#include "workerthreads.h"

#include <QDir>

#include <atomic>
#include <utility>

namespace PhosphorServiceFiles {

struct AppLinks::Queue
{
    std::shared_ptr<std::atomic<bool>> canceled = std::make_shared<std::atomic<bool>>(false);
    /// Lives in `thread`, and is deleted there.
    AppLinkWorker* worker = new AppLinkWorker(canceled);
    WorkerThread thread{worker, QStringLiteral("app-links"), canceled};
    quint64 lastId = 0;
};

struct AppLinks::Call : AppLinkRequest
{
};

AppLinks::AppLinks(QObject* parent)
    : QObject(parent)
    , m_queue(std::make_unique<Queue>())
{
    connect(m_queue->worker, &AppLinkWorker::finished, this, &AppLinks::finished);
}

AppLinks::~AppLinks() = default;

QString AppLinks::folder() const
{
    return m_folder;
}

void AppLinks::setFolder(const QString& folder)
{
    if (folder == m_folder) {
        return;
    }
    m_folder = folder;
    Q_EMIT folderChanged();
}

QString AppLinks::approvalStore() const
{
    return m_approvalStore;
}

void AppLinks::setApprovalStore(const QString& path)
{
    if (path == m_approvalStore) {
        return;
    }
    m_approvalStore = path;
    Q_EMIT approvalStoreChanged();
}

QStringList AppLinks::terminalCommand() const
{
    return m_terminalCommand;
}

void AppLinks::setTerminalCommand(const QStringList& command)
{
    if (command == m_terminalCommand) {
        return;
    }
    m_terminalCommand = command;
    Q_EMIT terminalCommandChanged();
}

QStringList AppLinks::removedVariables() const
{
    return m_removedVariables;
}

void AppLinks::setRemovedVariables(const QStringList& names)
{
    if (names == m_removedVariables) {
        return;
    }
    m_removedVariables = names;
    Q_EMIT removedVariablesChanged();
}

quint64 AppLinks::inspect(const QByteArray& fileName)
{
    Call call;
    call.operation = Operation::Inspect;
    call.fileName = fileName;
    return start(std::move(call));
}

quint64 AppLinks::allow(const QByteArray& fileName, const QByteArray& token)
{
    Call call;
    call.operation = Operation::Allow;
    call.fileName = fileName;
    call.token = token;
    return start(std::move(call));
}

quint64 AppLinks::disallow(const QByteArray& fileName)
{
    Call call;
    call.operation = Operation::Disallow;
    call.fileName = fileName;
    return start(std::move(call));
}

quint64 AppLinks::launch(const QByteArray& fileName, const QString& action, const QString& activationToken)
{
    Call call;
    call.operation = Operation::Launch;
    call.fileName = fileName;
    call.action = action;
    call.activationToken = activationToken;
    return start(std::move(call));
}

quint64 AppLinks::makeAppLink(const QString& source, const QString& baseName)
{
    Call call;
    call.operation = Operation::MakeAppLink;
    call.target = source;
    call.baseName = baseName;
    return start(std::move(call));
}

quint64 AppLinks::makeLocationLink(const QString& address, const QString& baseName)
{
    Call call;
    call.operation = Operation::MakeLocationLink;
    call.target = address;
    call.baseName = baseName;
    return start(std::move(call));
}

quint64 AppLinks::start(Call call)
{
    call.id = ++m_queue->lastId;
    call.folder = m_folder;
    call.approvalStore = m_approvalStore;
    // The environment is read here and not in the worker, because the program
    // can change it.
    call.context = {.variables = QProcessEnvironment::systemEnvironment(),
                    .home = QDir::homePath(),
                    .terminalCommand = m_terminalCommand,
                    .removedVariables = m_removedVariables};
    call.languages = desktopFileLanguages();
    call.appFolders = appFoldersFromEnvironment();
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
