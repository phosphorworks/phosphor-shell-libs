// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QDeadlineTimer>
#include <QObject>
#include <QSemaphore>
#include <QThread>

#include <atomic>
#include <memory>
#include <optional>

namespace PhosphorServiceFiles {

/// How long the destructor of an owner waits for its thread, and how long the
/// exit of the program waits for all threads together. A call into a dead
/// network folder can hang, and the program must not hang with it.
inline constexpr int kThreadGraceMs = 500;

/// A thread that ends only after the last call of its owner. The end of a thread
/// deletes data that Qt uses while another thread makes a call into it. So the
/// thread waits here when its event loop has ended.
class OwnedThread : public QThread
{
public:
    /// The owner makes no more calls. The thread can end.
    void release();
    /// Waits until the thread does no more work. A thread that is released has
    /// ended then. Another one has only left its event loop.
    void waitForEndOfWork(QDeadlineTimer deadline);

protected:
    void run() override;

private:
    QSemaphore m_loopEnded;
    QSemaphore m_released;
    std::atomic<bool> m_isReleased = false;
};

/// A thread with one worker in it, which can outlive its owner.
///
/// `canceled` tells the worker to end its work. The destructor sets it, waits
/// for the thread, and leaves a thread alone that hangs in the file system. That
/// one ends when its call returns.
///
/// `std::exit()` destroys the static objects of Qt, also while an owner lives.
/// A thread that then works on crashes the program. So an exit handler cancels
/// the work of each thread, and waits for the end of its event loop. The thread
/// itself stays if its owner lives then, because the owner or another worker can
/// be in a call into it. It never works again. A thread that is made after that
/// does not start, and its worker does nothing.
class WorkerThread
{
public:
    /// Takes the worker, which has no parent. It is deleted in the thread.
    WorkerThread(QObject* worker, const QString& name, std::shared_ptr<std::atomic<bool>> canceled);
    Q_DISABLE_COPY_MOVE(WorkerThread)
    ~WorkerThread();

    /// Cancels the work and does not wait. The time of the destructor begins
    /// here, so an owner of two threads stops both and then waits only once.
    void stop();

private:
    QObject* m_worker;
    std::shared_ptr<OwnedThread> m_thread = std::make_shared<OwnedThread>();
    std::shared_ptr<std::atomic<bool>> m_canceled;
    std::optional<QDeadlineTimer> m_deadline;
};

} // namespace PhosphorServiceFiles
