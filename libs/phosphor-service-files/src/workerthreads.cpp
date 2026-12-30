// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "workerthreads.h"

#include <QMimeDatabase>
#include <QMutex>
#include <QMutexLocker>

#include <cstdlib>
#include <utility>
#include <vector>

#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

struct KeptThread
{
    std::shared_ptr<OwnedThread> thread;
    std::shared_ptr<std::atomic<bool>> canceled;
};

struct KeptThreads
{
    QMutex mutex;
    std::vector<KeptThread> threads;
    pid_t process = 0;
    /// The exit handler took the list, and stops no later thread.
    bool ended = false;
};

/// Never destroyed, because an owner can live longer than a static object.
KeptThreads& kept()
{
    static auto* const threads = new KeptThreads;
    return *threads;
}

void stopAtExit()
{
    if (::getpid() != kept().process) {
        return; // a forked child has the memory of the threads, and no thread
    }
    std::vector<KeptThread> threads;
    {
        const QMutexLocker lock(&kept().mutex);
        kept().ended = true;
        threads = kept().threads;
    }
    for (const KeptThread& item : threads) {
        *item.canceled = true;
        item.thread->quit();
    }
    const QDeadlineTimer deadline(kThreadGraceMs);
    for (const KeptThread& item : threads) {
        item.thread->waitForEndOfWork(deadline);
    }
}

/// Starts a thread and keeps it until it has finished. False, with no start,
/// when the exit of the program has stopped the threads already.
bool startThread(const std::shared_ptr<OwnedThread>& thread, const std::shared_ptr<std::atomic<bool>>& canceled)
{
    KeptThreads& all = kept();
    const QMutexLocker lock(&all.mutex);
    if (all.ended) {
        return false;
    }
    if (all.process == 0) {
        all.process = ::getpid();
        // An exit handler runs before the destructor of each static object
        // that is older. So make the ones that a scan uses first.
        QMimeDatabase().mimeTypeForName(QStringLiteral("application/octet-stream"));
        std::atexit(&stopAtExit);
    }
    all.threads.push_back({thread, canceled});
    // With the lock, because a start undoes a quit() that came before it.
    thread->start();
    return true;
}

/// Drops each thread that has finished. One that hangs in the file system
/// stays until a later call.
void dropFinishedThreads()
{
    KeptThreads& all = kept();
    const QMutexLocker lock(&all.mutex);
    std::erase_if(all.threads, [](const KeptThread& item) {
        return item.thread->isFinished();
    });
}

} // namespace

void OwnedThread::release()
{
    m_isReleased = true;
    m_released.release();
}

void OwnedThread::waitForEndOfWork(QDeadlineTimer deadline)
{
    if (isRunning()) {
        if (!m_loopEnded.tryAcquire(1, deadline)) {
            return;
        }
        m_loopEnded.release(); // for the next wait
    }
    if (m_isReleased) {
        wait(deadline);
    }
}

void OwnedThread::run()
{
    exec();
    m_loopEnded.release();
    m_released.acquire();
}

WorkerThread::WorkerThread(QObject* worker, const QString& name, std::shared_ptr<std::atomic<bool>> canceled)
    : m_worker(worker)
    , m_canceled(std::move(canceled))
{
    m_thread->setObjectName(name);
    m_worker->moveToThread(m_thread.get());
    QObject::connect(m_worker, &QObject::destroyed, m_thread.get(), &QThread::quit, Qt::DirectConnection);
    if (!startThread(m_thread, m_canceled)) {
        // The program ends. The worker is not deleted, because no thread runs
        // its events.
        *m_canceled = true;
    }
}

void WorkerThread::stop()
{
    if (m_deadline) {
        return;
    }
    m_deadline = QDeadlineTimer(kThreadGraceMs);
    *m_canceled = true;
    m_worker->deleteLater();
    const QMutexLocker lock(&kept().mutex);
    if (!kept().ended) {
        m_thread->release();
    }
    // Else the thread sleeps until the program has ended. Its end would run
    // code of Qt while the exit destroys the static objects.
}

WorkerThread::~WorkerThread()
{
    stop();
    m_thread->waitForEndOfWork(*m_deadline);
    dropFinishedThreads();
}

} // namespace PhosphorServiceFiles
