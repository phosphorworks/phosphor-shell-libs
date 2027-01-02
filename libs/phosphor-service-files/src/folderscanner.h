// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "folderworker.h"
#include "workerthreads.h"

#include <QStandardPaths>
#include <QString>

#include <atomic>
#include <memory>
#include <optional>

namespace PhosphorServiceFiles {

/// Reads and follows one folder that `user-dirs.dirs` names, for an object of the main thread. It has the worker and
/// its thread.
class FolderScanner
{
public:
    FolderScanner(QStandardPaths::StandardLocation location, const QString& threadName);

    /// Its signals tell that `take()` has a result, and that `start()` must read the path again.
    [[nodiscard]] FolderWorker* worker() const;
    /// Takes the path from the environment and begins to read. Gives the path, also when the folder is missing.
    QString start(const QString& approvalStore = {});
    /// Makes the folder of the newest `start()` and reads it. A failure is in the log.
    void makeFolder();
    /// The result of the newest `start()`. Nothing when it was taken or did not come yet. It logs each fault of the
    /// worker.
    [[nodiscard]] std::optional<FolderResult> take();

private:
    const QStandardPaths::StandardLocation m_location;
    std::shared_ptr<FolderMailbox> m_mailbox = std::make_shared<FolderMailbox>();
    /// Lives in `m_thread`, and is deleted there.
    FolderWorker* m_worker = new FolderWorker(m_mailbox);
    WorkerThread m_thread;
    /// The serial of the last request. Another result is out of date.
    quint64 m_serial = 0;
};

} // namespace PhosphorServiceFiles
