// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "listenerworker_p.h"

#include <polkitqt1-agent-listener.h>
#include <polkitqt1-agent-session.h>
#include <polkitqt1-subject.h>

#include <QAbstractEventDispatcher>
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QSemaphore>
#include <QThread>

#include <chrono>
#include <utility>
#include <vector>

namespace PhosphorServicePolkit::detail {

using namespace std::chrono_literals;

namespace {

constexpr auto kEndTimeout = 1s;

class AgentThread;

/// The thread of all workers. It stays when a call to polkitd still waits after
/// the last release(), and the next worker uses it again.
struct SharedThread
{
    AgentThread* thread = nullptr;
    int workers = 0;
    /// quit() was called, and the thread did not end in the time.
    bool ending = false;
};
SharedThread s_shared;

} // namespace

class PolkitListener : public PolkitQt1::Agent::Listener
{
public:
    explicit PolkitListener(ListenerWorker& worker)
        : m_worker(worker)
    {
    }

    void initiateAuthentication(const QString& actionId, const QString& message, const QString& iconName,
                                const PolkitQt1::Details& details, const QString& cookie,
                                const PolkitQt1::Identity::List& identities,
                                PolkitQt1::Agent::AsyncResult* result) override
    {
        // polkit-qt makes the result for the listener and never deletes it.
        m_worker.begin({0, actionId, message, iconName, details, cookie, identities},
                       std::unique_ptr<PolkitQt1::Agent::AsyncResult>(result));
    }

    bool initiateAuthenticationFinish() override
    {
        return true;
    }

    void cancelAuthentication() override
    {
        Q_EMIT m_worker.withdrawn();
    }

private:
    ListenerWorker& m_worker;
};

ListenerWorker::ListenerWorker() = default;

ListenerWorker::~ListenerWorker()
{
    stop();
}

namespace {

class AgentThread : public QThread
{
public:
    /// The workers to stop when the event loop ends. The thread of the
    /// application changes the list, and never after quit().
    std::vector<std::unique_ptr<ListenerWorker>> workers;

protected:
    void run() override
    {
        exec();
        workers.clear();
        // GDBus frees what the end of a proxy leaves in calls of this context.
        while (eventDispatcher()->processEvents(QEventLoop::AllEvents)) { }
    }
};

/// Ends the thread. No worker can use it after this call, also when the thread
/// does not end in the time.
void endThread(QDeadlineTimer deadline)
{
    s_shared.ending = true;
    s_shared.thread->quit();
    if (!s_shared.thread->wait(deadline))
        return;
    std::unique_ptr<AgentThread>(std::exchange(s_shared.thread, nullptr)).reset();
    s_shared.ending = false;
}

} // namespace

ListenerWorker* ListenerWorker::create()
{
    // Only a second application can come here with a thread that ends. Two
    // threads at a time are not safe for polkit-qt.
    if (s_shared.ending)
        endThread(QDeadlineTimer::Forever);
    if (!s_shared.thread) {
        s_shared.thread = new AgentThread;
        s_shared.thread->setObjectName(QStringLiteral("polkit-agent"));
        s_shared.thread->start();
    }
    ++s_shared.workers;
    auto* worker = new ListenerWorker;
    worker->moveToThread(s_shared.thread);
    s_shared.thread->workers.emplace_back(worker);
    return worker;
}

void ListenerWorker::release(ListenerWorker* worker)
{
    --s_shared.workers;
    if (!QCoreApplication::instance() || QCoreApplication::closingDown()) {
        // Qt delivers no more events, as for an agent that is a child of the
        // application. The thread stops its workers at its end.
        if (s_shared.workers == 0)
            endThread(QDeadlineTimer(kEndTimeout));
        return;
    }
    // The worker deletes itself in its own thread.
    std::erase_if(s_shared.thread->workers, [worker](std::unique_ptr<ListenerWorker>& other) {
        return other.get() == worker && other.release();
    });
    const auto stopped = std::make_shared<QSemaphore>();
    QMetaObject::invokeMethod(
        worker,
        [worker, stopped] {
            worker->stop();
            worker->deleteLater();
            stopped->release();
        },
        Qt::QueuedConnection);
    // This was the last call in the queue, so no call to polkitd can hold the
    // end of the thread.
    if (stopped->tryAcquire(1, kEndTimeout) && s_shared.workers == 0)
        endThread(QDeadlineTimer::Forever);
}

void ListenerWorker::registerAgent(const QString& sessionId, const QString& objectPath)
{
    QMetaObject::invokeMethod(
        this,
        [this, sessionId, objectPath] {
            if (!m_listener)
                m_listener = std::make_unique<PolkitListener>(*this);
            const PolkitQt1::UnixSessionSubject subject = sessionId.isEmpty()
                ? PolkitQt1::UnixSessionSubject(static_cast<qint64>(QCoreApplication::applicationPid()))
                : PolkitQt1::UnixSessionSubject(sessionId);
            Q_EMIT registrationFinished(m_listener->registerListener(subject, objectPath));
        },
        Qt::QueuedConnection);
}

void ListenerWorker::finish(uint64_t id)
{
    QMetaObject::invokeMethod(
        this,
        [this, id] {
            if (const auto node = m_open.extract(id))
                node.mapped()->setCompleted();
        },
        Qt::QueuedConnection);
}

void ListenerWorker::begin(ListenerRequest request, std::unique_ptr<PolkitQt1::Agent::AsyncResult> result)
{
    // The agent shows one request at a time. The older one ends here, so polkitd
    // cannot withdraw it when the agent already shows the new one.
    finishAll();
    request.id = ++m_lastId;
    m_open.emplace(request.id, std::move(result));
    Q_EMIT requested(request);
}

void ListenerWorker::finishAll()
{
    for (const auto& [id, result] : std::exchange(m_open, {}))
        result->setCompleted();
}

void ListenerWorker::stop()
{
    finishAll();
    m_listener.reset();
}

} // namespace PhosphorServicePolkit::detail
