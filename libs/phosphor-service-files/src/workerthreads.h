// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QDeadlineTimer>
#include <QObject>
#include <QThread>

#include <atomic>
#include <memory>
#include <optional>

namespace PhosphorServiceFiles {

/// How long the destructor of an owner waits for its thread, and how long the
/// exit of the program waits for all threads together. A call into a dead
/// network folder can hang, and the program must not hang with it.
inline constexpr int kThreadGraceMs = 500;

/// A thread with one worker in it, which can outlive its owner.
///
/// `canceled` tells the worker to end its work. The destructor sets it, waits
/// for the thread, and leaves a thread alone that hangs in the file system. That
/// one ends when its call returns.
///
/// `std::exit()` destroys the static objects of Qt, also while an owner lives.
/// A thread that then works on crashes the program. So an exit handler cancels
/// the work of each thread, and waits for its end. A thread that is made after
/// that does not start, and its worker does nothing.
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
    /// The thread ends when the worker is deleted and `stop()` has made its last
    /// call for the worker. Before that, Qt still uses the thread for the call.
    static void finishPart(std::atomic<int>& openParts, QThread& thread);

    QObject* m_worker;
    std::shared_ptr<std::atomic<int>> m_openParts = std::make_shared<std::atomic<int>>(2);
    std::shared_ptr<QThread> m_thread = std::make_shared<QThread>();
    std::shared_ptr<std::atomic<bool>> m_canceled;
    std::optional<QDeadlineTimer> m_deadline;
};

} // namespace PhosphorServiceFiles
