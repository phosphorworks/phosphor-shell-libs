// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "folderscanner.h"

#include "desktopfile.h"

#include <QDir>
#include <QLoggingCategory>
#include <QMutexLocker>

#include <utility>

namespace PhosphorServiceFiles {

namespace {

Q_LOGGING_CATEGORY(lcFolderScanner, "phosphor.service.files")

} // namespace

FolderScanner::FolderScanner(QStandardPaths::StandardLocation location, const QString& threadName)
    : m_location(location)
    , m_thread(m_worker, threadName, std::shared_ptr<std::atomic<bool>>(m_mailbox, &m_mailbox->canceled))
{
}

FolderWorker* FolderScanner::worker() const
{
    return m_worker;
}

QString FolderScanner::start(const QString& approvalStore)
{
    // The environment is read here and not in the thread of the worker, because
    // the program can change it.
    FolderRequest request;
    request.userDirsFile = QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                                           + QLatin1String("/user-dirs.dirs"));
    // Before Qt reads the file for the path of the folder.
    request.userDirsStamp = stampOfPath(request.userDirsFile);
    request.serial = ++m_serial;
    request.folder = QDir::cleanPath(QStandardPaths::writableLocation(m_location));
    request.home = QDir::homePath();
    request.languages = desktopFileLanguages();
    request.appFolders = appFoldersFromEnvironment();
    if (QDir::isAbsolutePath(approvalStore)) {
        request.approvalStore = QDir::cleanPath(approvalStore);
    }
    QString folder = request.folder;
    QMetaObject::invokeMethod(
        m_worker,
        [worker = m_worker, request = std::move(request)] {
            worker->setRequest(request);
        },
        Qt::QueuedConnection);
    return folder;
}

void FolderScanner::makeFolder()
{
    QMetaObject::invokeMethod(m_worker, &FolderWorker::makeFolder, Qt::QueuedConnection);
}

std::optional<FolderResult> FolderScanner::take()
{
    std::optional<FolderResult> result;
    {
        const QMutexLocker lock(&m_mailbox->mutex);
        result = std::exchange(m_mailbox->result, std::nullopt);
    }
    if (!result) {
        return std::nullopt; // an earlier signal took it
    }
    if (!result->warning.isEmpty()) {
        qCWarning(lcFolderScanner).noquote() << result->warning;
    }
    if (result->serial != m_serial) {
        return std::nullopt; // of an older request
    }
    return result;
}

} // namespace PhosphorServiceFiles
