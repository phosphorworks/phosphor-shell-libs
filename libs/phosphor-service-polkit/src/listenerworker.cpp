// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Before the headers of Qt: a header of GIO has a member `signals`, which is a
// keyword of Qt.
#include <polkit/polkit.h>

#include "listenerworker_p.h"

#include <polkitqt1-agent-listener.h>
#include <polkitqt1-agent-session.h>
#include <polkitqt1-subject.h>

#include <QAbstractEventDispatcher>
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QSemaphore>
#include <QSet>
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

struct Unref
{
    void operator()(gpointer object) const
    {
        g_object_unref(object);
    }
};

/// Takes back a registration that polkitd can still accept after its call timed out. It would be an agent without a
/// listener, and polkitd refuses each later one. polkitd reads the calls of a connection in order, and it refuses this
/// one for an agent of a different connection. The call does not wait, because polkitd can still hang.
void withdrawLateRegistration(GDBusConnection* bus, const PolkitQt1::Subject& subject, const QString& objectPath)
{
    if (!bus || !subject.isValid())
        return;
    GVariantBuilder details;
    g_variant_builder_init(&details, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(
        &details, "{sv}", "session-id",
        g_variant_new_string(polkit_unix_session_get_session_id(POLKIT_UNIX_SESSION(subject.subject()))));
    g_dbus_connection_call(bus, "org.freedesktop.PolicyKit1", "/org/freedesktop/PolicyKit1/Authority",
                           "org.freedesktop.PolicyKit1.Authority", "UnregisterAuthenticationAgent",
                           g_variant_new("((sa{sv})s)", "unix-session", &details, objectPath.toUtf8().constData()),
                           nullptr, G_DBUS_CALL_FLAGS_NO_AUTO_START, -1, nullptr, nullptr, nullptr);
    // The connection can close now. The bus can then drop what it did not read, also when it was written. It reads the
    // calls in order, so its own answer tells that it has the one above. This does not wait for polkitd.
    if (GVariant* const answer =
            g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                                        "GetId", nullptr, nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr))
        g_variant_unref(answer);
}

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
    /// The object paths of the registered listeners. Only this thread uses it.
    QSet<QString> registeredPaths;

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
            Q_EMIT registrationFinished(tryRegistration(sessionId, objectPath));
        },
        Qt::QueuedConnection);
}

bool ListenerWorker::tryRegistration(const QString& sessionId, const QString& objectPath)
{
    if (!m_listener)
        m_listener = std::make_unique<PolkitListener>(*this);
    const PolkitQt1::UnixSessionSubject subject = sessionId.isEmpty()
        ? PolkitQt1::UnixSessionSubject(static_cast<qint64>(QCoreApplication::applicationPid()))
        : PolkitQt1::UnixSessionSubject(sessionId);
    // libpolkit closes the connection of the program after a failure when nothing else uses it.
    const std::unique_ptr<GDBusConnection, Unref> bus(g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, nullptr));
    auto& registeredPaths = static_cast<AgentThread*>(thread())->registeredPaths;
    if (m_listener->registerListener(subject, objectPath)) {
        m_objectPath = objectPath;
        registeredPaths.insert(objectPath);
        return true;
    }
    // A different agent of this program can have the path.
    if (!registeredPaths.contains(objectPath))
        withdrawLateRegistration(bus.get(), subject, objectPath);
    return false;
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
    if (!m_objectPath.isEmpty())
        static_cast<AgentThread*>(thread())->registeredPaths.remove(std::exchange(m_objectPath, {}));
}

} // namespace PhosphorServicePolkit::detail
