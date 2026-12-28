// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "transferworker.h"
#include "workerthreads.h"

#include <QObject>

#include <atomic>
#include <map>
#include <memory>

namespace PhosphorServiceFiles {

/// The copies of one `FileActions` that have not ended. It lives in the thread
/// of the program.
///
/// Each copy has a thread of its own. So a question or a slow disk stops only its
/// own copy.
class TransferJobs : public QObject
{
    Q_OBJECT

public:
    /// Keeps the call until `start()`.
    void add(TransferRequest request);
    void start(quint64 id);
    void answer(quint64 question, FileConflictAnswer answer, bool forAll);
    /// Does nothing when no copy has this id.
    void cancel(quint64 id);
    /// Ends each copy, and does not wait. The destructor waits.
    void stop();

Q_SIGNALS:
    void conflict(const PhosphorServiceFiles::FileConflict& conflict);
    void progress(const PhosphorServiceFiles::FileTransferProgress& progress);
    void ended(const PhosphorServiceFiles::FileActionResult& result, const PhosphorServiceFiles::UndoStep& step);

private:
    struct Job
    {
        TransferRequest request;
        std::shared_ptr<std::atomic<bool>> isCanceled = std::make_shared<std::atomic<bool>>(false);
        /// The question that has no answer yet, or 0.
        quint64 question = 0;
        /// Lives in `thread`, and is deleted there.
        TransferWorker* worker = nullptr;
        std::unique_ptr<WorkerThread> thread;
    };

    std::map<quint64, Job> m_jobs;
};

} // namespace PhosphorServiceFiles
