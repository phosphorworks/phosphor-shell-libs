// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "workerthreads.h"

#include <QSemaphore>
#include <QTest>

using namespace PhosphorServiceFiles;

namespace {

std::shared_ptr<std::atomic<bool>> notCanceled()
{
    return std::make_shared<std::atomic<bool>>(false);
}

/// Its worker is deleted in the test, so nothing destroys it. The leak check
/// finds it here.
WorkerThread* volatile s_owner = nullptr;

} // namespace

class WorkerThreadsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// The owner can still be in a call into Qt for the thread when the worker is
    /// deleted. The thread must not end before that call returns.
    void theThreadWaitsForItsOwner()
    {
        auto* const worker = new QObject;
        s_owner = new WorkerThread(worker, QStringLiteral("test"), notCanceled());
        QThread* const thread = worker->thread();
        QSemaphore deleted;
        connect(
            worker, &QObject::destroyed, thread,
            [&] {
                deleted.release();
            },
            Qt::DirectConnection);
        worker->deleteLater();
        QVERIFY(deleted.tryAcquire(1, 10000));
        QVERIFY(!thread->wait(200));
        thread->quit();
        QVERIFY(thread->wait(10000));
    }

    /// The worker still gets each call that came before the end.
    void waitingCallsRunBeforeTheEnd()
    {
        for (int i = 0; i < 500; ++i) {
            int calls = 0;
            {
                auto* const worker = new QObject;
                const WorkerThread thread(worker, QStringLiteral("test"), notCanceled());
                for (int call = 0; call < 3; ++call) {
                    QMetaObject::invokeMethod(
                        worker,
                        [&] {
                            ++calls;
                        },
                        Qt::QueuedConnection);
                }
            }
            QCOMPARE(calls, 3);
        }
    }
};

QTEST_GUILESS_MAIN(WorkerThreadsTest)
#include "test_workerthreads.moc"
