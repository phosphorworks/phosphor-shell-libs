// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "transferstep.h"
#include "transfertask.h"
#include "transferworker.h"
#include "trashfolder.h"
#include "workerthreads.h"

#include <QObject>

#include <atomic>
#include <map>
#include <memory>

namespace PhosphorServiceFiles {

/// The copies, the moves, the new archives and the files from templates of one `FileActions` that
/// have not ended. It lives in the thread of the program.
///
/// Each one has a thread of its own. So a question or a slow disk stops only
/// its own call.
class TransferJobs : public QObject
{
    Q_OBJECT

public:
    /// Keeps the call until `start()`. One with `TransferRequest::findsIds` gets its thread at once, and looks
    /// at its files.
    void add(TransferRequest request);
    void start(quint64 id);
    /// The call with this id is an undo. It can become the undo of a copy or a
    /// move, and `cancel()` counts from now on.
    void expectUndo(quint64 id);
    void startUndo(quint64 id, FileAction action, const Transfers& transfers, const TrashEnvironment& trash);
    /// The call ended without a start.
    void forget(quint64 id);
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
        TransferTask* task = nullptr;
        bool isStarted = false;
        std::unique_ptr<WorkerThread> thread;
    };

    /// Makes the task and its thread.
    template<typename MakeTask>
    void make(Job& job, MakeTask makeTask);
    void makeTransfer(Job& job);
    static void run(Job& job);
    /// Gives the job whose question this is, and takes the question.
    [[nodiscard]] Job* takeQuestion(quint64 question);
    /// Keeps the question. False when the call is over for the user.
    [[nodiscard]] bool keepQuestion(quint64 id, quint64 question);

    std::map<quint64, Job> m_jobs;
};

} // namespace PhosphorServiceFiles
