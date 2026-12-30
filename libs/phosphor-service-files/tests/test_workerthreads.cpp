// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "workerthreads.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSemaphore>
#include <QTest>

#include <atomic>
#include <cstdlib>
#include <functional>
#include <memory>
#include <thread>

#include <dlfcn.h>
#include <sys/resource.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;

namespace {

std::shared_ptr<std::atomic<bool>> notCanceled()
{
    return std::make_shared<std::atomic<bool>>(false);
}

/// Set by a test: runs in `deleteLater()` of this worker, before it returns.
std::atomic<QObject*> s_worker = nullptr;
std::function<void()> s_inCall;

/// Exit codes of the child.
constexpr int kNoSetup = 2;
constexpr int kEndedTooEarly = 9;
constexpr int kWorkedTooLate = 10;
constexpr int kWaitedTooLong = 11;

void waitUntil(const std::atomic<bool>& isNow)
{
    while (!isNow) {
        ::usleep(1000);
    }
}

/// Another thread calls std::exit() while the owner is in deleteLater().
int runOwnerChild()
{
    static std::atomic<bool> s_isInCall = false;
    static std::atomic<bool> s_isEnding = false;
    static std::atomic<bool> s_isChecked = false;
    // Before the first thread, so it runs after the handler of the library. The
    // program must not end before the check.
    if (std::atexit([] {
            waitUntil(s_isChecked);
        })
        != 0) {
        return kNoSetup;
    }
    auto* const worker = new QObject;
    WorkerThread owner(worker, QStringLiteral("test"), notCanceled());
    QThread* const thread = worker->thread();
    // After the first thread, so it runs just before the handler of the library.
    if (std::atexit([] {
            s_isEnding = true;
        })
        != 0) {
        return kNoSetup;
    }
    s_inCall = [thread] {
        s_isInCall = true;
        waitUntil(s_isEnding);
        // Qt can still use the data of the thread here.
        if (thread->wait(300)) {
            std::_Exit(kEndedTooEarly);
        }
        s_isChecked = true;
    };
    s_worker = worker;
    std::thread([] {
        waitUntil(s_isInCall);
        std::exit(0);
    }).detach();
    owner.stop();
    for (;;) {
        ::pause(); // until the other thread has ended the program
    }
}

/// The owner lives during the exit, and makes a call after the library has
/// ended the work of its threads.
int runCallChild()
{
    static QObject* s_receiver = nullptr;
    static WorkerThread* s_owner = nullptr;
    static std::atomic<bool> s_hasWorked = false;
    if (std::atexit([] {
            // An end of the thread deletes data that such a call uses.
            if (s_receiver->thread()->wait(300)) {
                std::_Exit(kEndedTooEarly);
            }
            QMetaObject::invokeMethod(
                s_receiver,
                [] {
                    s_hasWorked = true;
                },
                Qt::QueuedConnection);
            QElapsedTimer time;
            time.start();
            delete s_owner;
            if (time.elapsed() >= kThreadGraceMs) {
                std::_Exit(kWaitedTooLong);
            }
            ::usleep(200'000);
            if (s_hasWorked) {
                std::_Exit(kWorkedTooLate);
            }
        })
        != 0) {
        return kNoSetup;
    }
    s_receiver = new QObject;
    s_owner = new WorkerThread(s_receiver, QStringLiteral("test"), notCanceled());
    std::exit(0);
}

int runExitChild(const QByteArray& mode, int argc, char** argv)
{
    const rlimit noCore{0, 0};
    ::setrlimit(RLIMIT_CORE, &noCore); // a crash leaves no core file
    const QCoreApplication app(argc, argv);
    return mode == "owner" ? runOwnerChild() : runCallChild();
}

} // namespace

/// Takes the place of the function of Qt in this program.
void QObject::deleteLater()
{
    static const auto real = reinterpret_cast<void (*)(QObject*)>(::dlsym(RTLD_NEXT, "_ZN7QObject11deleteLaterEv"));
    const bool staysInCall = this == s_worker;
    real(this);
    if (staysInCall) {
        s_worker = nullptr;
        s_inCall();
    }
}

class WorkerThreadsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// The owner can still be in a call into Qt for the thread when the worker is
    /// deleted. The thread must not end before that call returns.
    void theThreadWaitsForItsOwner()
    {
        QSemaphore deleted;
        // The end of the thread can come after this test.
        const auto finished = std::make_shared<QSemaphore>();
        bool isDeleted = false;
        bool isTooEarly = true;
        {
            auto* const worker = new QObject;
            const WorkerThread owner(worker, QStringLiteral("test"), notCanceled());
            QThread* const thread = worker->thread();
            connect(
                worker, &QObject::destroyed, thread,
                [&] {
                    deleted.release();
                },
                Qt::DirectConnection);
            connect(
                thread, &QThread::finished, thread,
                [finished] {
                    finished->release();
                },
                Qt::DirectConnection);
            s_inCall = [&, thread] {
                isDeleted = deleted.tryAcquire(1, 10000);
                isTooEarly = thread->wait(200);
            };
            s_worker = worker;
        }
        QVERIFY(isDeleted);
        QVERIFY(!isTooEarly);
        QVERIFY(finished->tryAcquire(1, 10000));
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

    /// The exit must not end the thread under a call either.
    void theExitKeepsTheThread_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("while the owner deletes the worker") << QStringLiteral("owner");
        QTest::newRow("before a call of the owner") << QStringLiteral("call");
    }

    void theExitKeepsTheThread()
    {
        QFETCH(QString, mode);
        QProcess child;
        child.setProcessChannelMode(QProcess::ForwardedChannels);
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("EXIT_MODE"), mode);
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), QStringList());
        QVERIFY2(child.waitForFinished(60000), "the exit does not end");
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QVERIFY2(child.exitCode() != kEndedTooEarly, "the thread ended under its owner");
        QVERIFY2(child.exitCode() != kWorkedTooLate, "the thread worked after the exit handler");
        QVERIFY2(child.exitCode() != kWaitedTooLong, "the owner waited for a thread that sleeps");
        QCOMPARE(child.exitCode(), 0);
    }
};

int main(int argc, char** argv)
{
    if (const QByteArray mode = qgetenv("EXIT_MODE"); !mode.isEmpty()) {
        return runExitChild(mode, argc, argv);
    }
    QCoreApplication app(argc, argv);
    WorkerThreadsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_workerthreads.moc"
