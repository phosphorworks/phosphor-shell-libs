// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "transferjobs.h"

#include "packtask.h"
#include "templatetask.h"
#include "undotask.h"

#include <utility>

namespace PhosphorServiceFiles {

void TransferJobs::add(TransferRequest request)
{
    const quint64 id = request.id;
    Job& job = m_jobs[id];
    job.request = std::move(request);
    if (job.request.findsIds) {
        makeTransfer(job);
        QMetaObject::invokeMethod(job.task, &TransferTask::prepare, Qt::QueuedConnection);
    }
}

template<typename MakeTask>
void TransferJobs::make(Job& job, MakeTask makeTask)
{
    // The end of the thread sets this one, and `isCanceled` is for the user.
    const auto isEnding = std::make_shared<std::atomic<bool>>(false);
    job.task = makeTask(TransferStop{isEnding, job.isCanceled});
    connect(job.task, &TransferTask::progress, this, &TransferJobs::progress);
    connect(job.task, &TransferTask::conflict, this, [this](const FileConflict& question) {
        if (keepQuestion(question.id, question.question)) {
            Q_EMIT conflict(question);
        }
    });
    connect(job.task, &TransferTask::ended, this, [this](const FileActionResult& result, const UndoStep& step) {
        m_jobs.erase(result.id); // its thread is idle now
        Q_EMIT ended(result, step);
    });
    job.thread = std::make_unique<WorkerThread>(job.task, QStringLiteral("file-transfer"), isEnding);
}

void TransferJobs::makeTransfer(Job& job)
{
    make(job, [&job](TransferStop stop) -> TransferTask* {
        if (job.request.action == FileAction::Pack) {
            return new PackTask(std::move(job.request), std::move(stop));
        }
        if (job.request.action == FileAction::NewTextFile) {
            return new TemplateTask(std::move(job.request), std::move(stop));
        }
        return new TransferWorker(std::move(job.request), std::move(stop));
    });
}

void TransferJobs::run(Job& job)
{
    job.isStarted = true;
    QMetaObject::invokeMethod(job.task, &TransferTask::run, Qt::QueuedConnection);
}

void TransferJobs::start(quint64 id)
{
    const auto found = m_jobs.find(id);
    if (found == m_jobs.end() || found->second.isStarted) {
        return;
    }
    if (!found->second.task) {
        makeTransfer(found->second);
    }
    run(found->second);
}

void TransferJobs::expectUndo(quint64 id)
{
    m_jobs[id];
}

void TransferJobs::startUndo(quint64 id, FileAction action, const Transfers& transfers, const TrashEnvironment& trash)
{
    Job& job = m_jobs[id];
    make(job, [&](TransferStop stop) {
        return new UndoTask(id, action, transfers, trash, std::move(stop));
    });
    run(job);
}

void TransferJobs::forget(quint64 id)
{
    const auto found = m_jobs.find(id);
    if (found != m_jobs.end() && !found->second.isStarted) {
        m_jobs.erase(found);
    }
}

bool TransferJobs::keepQuestion(quint64 id, quint64 question)
{
    const auto found = m_jobs.find(id);
    if (found == m_jobs.end() || *found->second.isCanceled) {
        return false;
    }
    found->second.question = question;
    return true;
}

TransferJobs::Job* TransferJobs::takeQuestion(quint64 question)
{
    for (auto& [id, job] : m_jobs) {
        if (question != 0 && job.question == question) {
            job.question = 0;
            return &job;
        }
    }
    return nullptr;
}

void TransferJobs::answer(quint64 question, FileConflictAnswer answer, bool forAll)
{
    switch (answer) {
    case FileConflictAnswer::Skip:
    case FileConflictAnswer::KeepBoth:
    case FileConflictAnswer::Replace:
        break;
    default:
        return; // QML can pass each number, and the question stays
    }
    if (const Job* const job = takeQuestion(question)) {
        QMetaObject::invokeMethod(
            job->task,
            [task = job->task, question, answer, forAll] {
                task->answer(question, answer, forAll);
            },
            Qt::QueuedConnection);
    }
}

void TransferJobs::cancel(quint64 id)
{
    const auto found = m_jobs.find(id);
    if (found == m_jobs.end()) {
        return;
    }
    *found->second.isCanceled = true;
    if (found->second.task) {
        QMetaObject::invokeMethod(found->second.task, &TransferTask::wake, Qt::QueuedConnection);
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
