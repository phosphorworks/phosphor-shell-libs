// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lookupthread_p.h"

#include <QCoreApplication>
#include <QObject>
#include <QPromise>

#include <array>
#include <atomic>
#include <memory>
#include <utility>

#include <pthread.h>

namespace PhosphorShellLauncher::Private {

namespace {

/// The one result of a look-up. The thread and the end of the application both
/// give one, and the first counts.
class Answer
{
public:
    using Connections = std::array<QMetaObject::Connection, 2>;

    Answer()
    {
        m_promise.start();
    }

    [[nodiscard]] QFuture<LookUpResult> future() const
    {
        return m_promise.future();
    }

    /// The connections that the answer ends. Set them before the thread starts.
    void setConnections(Connections connections)
    {
        m_connections = std::move(connections);
    }

    void give(LookUpResult result)
    {
        if (m_isGiven.exchange(true)) {
            return;
        }
        for (const QMetaObject::Connection& connection : m_connections) {
            QObject::disconnect(connection);
        }
        m_promise.addResult(std::move(result));
        m_promise.finish();
    }

private:
    QPromise<LookUpResult> m_promise;
    Connections m_connections;
    std::atomic<bool> m_isGiven = false;
};

/// The threads that look up an app now. Each one that hangs keeps its place.
std::atomic<int> threads = 0;

struct Job
{
    std::shared_ptr<Answer> answer;
    std::function<LookUpResult()> lookUp;
};

void* run(void* data)
{
    {
        const std::unique_ptr<Job> job(static_cast<Job*>(data));
        job->answer->give(job->lookUp());
    }
    --threads;
    return nullptr;
}

/// Starts a thread that nothing waits for. The result is the reason of a
/// failure. `std::thread` would throw then, and this library has no exceptions.
QString startThread(Job job)
{
    if (++threads > kMaxThreads) {
        --threads;
        return QStringLiteral("Too many apps wait for a disk that does not answer");
    }
    auto data = std::make_unique<Job>(std::move(job));
    pthread_t thread{};
    if (const int error = ::pthread_create(&thread, nullptr, &run, data.get()); error != 0) {
        --threads;
        return QStringLiteral("Cannot start a thread: %1").arg(qt_error_string(error));
    }
    // The thread owns it now.
    static_cast<void>(data.release());
    ::pthread_detach(thread);
    return {};
}

} // namespace

QFuture<LookUpResult> runInAThread(std::function<LookUpResult()> lookUp)
{
    const auto answer = std::make_shared<Answer>();
    if (QCoreApplication* const app = QCoreApplication::instance()) {
        // Weak, because the answer owns the connections.
        const auto quit = [weak = std::weak_ptr(answer)] {
            if (const auto open = weak.lock()) {
                open->give(std::unexpected(StartFailure{.reason = QStringLiteral("The program quits")}));
            }
        };
        // A program that did not start its event loop, or that left it before,
        // has only the second signal.
        answer->setConnections({QObject::connect(app, &QCoreApplication::aboutToQuit, app, quit, Qt::DirectConnection),
                                QObject::connect(app, &QObject::destroyed, app, quit, Qt::DirectConnection)});
    }
    if (const QString problem = startThread({.answer = answer, .lookUp = std::move(lookUp)}); !problem.isEmpty()) {
        answer->give(std::unexpected(StartFailure{.reason = problem}));
    }
    return answer->future();
}

} // namespace PhosphorShellLauncher::Private
