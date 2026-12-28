// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "workerthreads.h"

#include "folderworker.h"

#include <QDeadlineTimer>
#include <QMimeDatabase>
#include <QMutex>
#include <QMutexLocker>

#include <cstdlib>
#include <vector>

#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

struct KeptThread
{
    std::shared_ptr<QThread> thread;
    std::shared_ptr<FolderMailbox> mailbox;
};

struct KeptThreads
{
    QMutex mutex;
    std::vector<KeptThread> threads;
    pid_t process = 0;
    /// The exit handler took the list, and stops no later thread.
    bool ended = false;
};

/// Never destroyed, because a model can live longer than a static object.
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
        item.mailbox->canceled = true;
        item.thread->quit();
    }
    const QDeadlineTimer deadline(kThreadGraceMs);
    for (const KeptThread& item : threads) {
        item.thread->wait(deadline);
    }
}

} // namespace

bool startThread(const std::shared_ptr<QThread>& thread, const std::shared_ptr<FolderMailbox>& mailbox)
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
    all.threads.push_back({thread, mailbox});
    // With the lock, because a start undoes a quit() that came before it.
    thread->start();
    return true;
}

void dropFinishedThreads()
{
    KeptThreads& all = kept();
    const QMutexLocker lock(&all.mutex);
    std::erase_if(all.threads, [](const KeptThread& item) {
        return item.thread->isFinished();
    });
}

} // namespace PhosphorServiceFiles
