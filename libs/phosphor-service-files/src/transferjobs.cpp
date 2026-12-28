// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "transferjobs.h"

#include <utility>

namespace PhosphorServiceFiles {

void TransferJobs::add(TransferRequest request)
{
    const quint64 id = request.id;
    m_jobs[id].request = std::move(request);
}

void TransferJobs::start(quint64 id)
{
    const auto found = m_jobs.find(id);
    if (found == m_jobs.end() || found->second.worker) {
        return;
    }
    Job& job = found->second;
    // The end of the thread sets this one, and `isCanceled` is for the user.
    const auto isEnding = std::make_shared<std::atomic<bool>>(false);
    job.worker = new TransferWorker(std::move(job.request), isEnding, job.isCanceled);
    connect(job.worker, &TransferWorker::progress, this, &TransferJobs::progress);
    connect(job.worker, &TransferWorker::conflict, this, [this](const FileConflict& question) {
        const auto asked = m_jobs.find(question.id);
        if (asked != m_jobs.end() && !*asked->second.isCanceled) {
            asked->second.question = question.question;
            Q_EMIT conflict(question);
        }
    });
    connect(job.worker, &TransferWorker::ended, this, [this](const FileActionResult& result, const UndoStep& step) {
        m_jobs.erase(result.id); // its thread is idle now
        Q_EMIT ended(result, step);
    });
    job.thread = std::make_unique<WorkerThread>(job.worker, QStringLiteral("file-transfer"), isEnding);
    QMetaObject::invokeMethod(job.worker, &TransferWorker::run, Qt::QueuedConnection);
}

void TransferJobs::answer(quint64 question, FileConflictAnswer answer, bool forAll)
{
    switch (answer) {
    case FileConflictAnswer::Skip:
    case FileConflictAnswer::KeepBoth:
        break;
    default:
        return; // QML can pass each number, and the question stays
    }
    for (auto& [id, job] : m_jobs) {
        if (question != 0 && job.question == question) {
            job.question = 0;
            QMetaObject::invokeMethod(
                job.worker,
                [worker = job.worker, question, answer, forAll] {
                    worker->answer(question, answer, forAll);
                },
                Qt::QueuedConnection);
            return;
        }
    }
}

void TransferJobs::cancel(quint64 id)
{
    const auto found = m_jobs.find(id);
    if (found == m_jobs.end()) {
        return;
    }
    *found->second.isCanceled = true;
    if (found->second.worker) {
        QMetaObject::invokeMethod(found->second.worker, &TransferWorker::wake, Qt::QueuedConnection);
    }
}

void TransferJobs::stop()
{
    for (auto& [id, job] : m_jobs) {
        if (job.thread) {
            job.thread->stop();
        }
    }
}

} // namespace PhosphorServiceFiles
