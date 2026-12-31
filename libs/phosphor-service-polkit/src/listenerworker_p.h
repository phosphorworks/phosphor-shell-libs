// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <polkitqt1-details.h>
#include <polkitqt1-identity.h>

#include <QObject>
#include <QString>

#include <cstdint>
#include <memory>
#include <unordered_map>

namespace PolkitQt1::Agent {
class AsyncResult;
}

namespace PhosphorServicePolkit::detail {

class PolkitListener;

/// One authentication that polkitd asks for. The ID names it in
/// ListenerWorker::finish().
struct ListenerRequest
{
    uint64_t id = 0;
    QString actionId;
    QString message;
    QString iconName;
    PolkitQt1::Details details;
    QString cookie;
    PolkitQt1::Identity::List identities;
};

/**
 * @brief The polkit listener, in a thread of its own.
 *
 * libpolkit-agent registers, registers again after a restart of polkitd, and
 * unregisters with calls that wait for the answer of polkitd. All of them, and
 * each callback of the listener, run in the thread of this object, because the
 * event dispatcher of that thread has a GLib main context of its own. A polkitd
 * that does not answer stops only that thread.
 *
 * All workers share one thread: the list of listeners in polkit-qt is not safe
 * for several threads. create() and release() are for the thread of the
 * application. The other functions are safe in each thread, and the signals
 * come from the thread of the worker.
 */
class ListenerWorker : public QObject
{
    Q_OBJECT

public:
    /// Stops the worker. Only its own thread deletes it.
    ~ListenerWorker() override;

    [[nodiscard]] static ListenerWorker* create();
    /// Answers the open requests, unregisters, and deletes the worker. It waits
    /// a short time only, so a polkitd that does not answer cannot hold the end
    /// of the program.
    static void release(ListenerWorker* worker);

    void registerAgent(const QString& sessionId, const QString& objectPath);
    /// Tells polkitd that the request is over. Later calls do nothing.
    void finish(uint64_t id);

Q_SIGNALS:
    void registrationFinished(bool registered);
    void requested(const PhosphorServicePolkit::detail::ListenerRequest& request);
    /// polkitd took the open request back.
    void withdrawn();

private:
    friend class PolkitListener;

    ListenerWorker();

    [[nodiscard]] bool tryRegistration(const QString& sessionId, const QString& objectPath);
    void begin(ListenerRequest request, std::unique_ptr<PolkitQt1::Agent::AsyncResult> result);
    void finishAll();
    void stop();

    std::unique_ptr<PolkitListener> m_listener;
    /// The object path of the registered listener. Only the thread of the workers uses it.
    QString m_objectPath;
    std::unordered_map<uint64_t, std::unique_ptr<PolkitQt1::Agent::AsyncResult>> m_open;
    uint64_t m_lastId = 0;
};

} // namespace PhosphorServicePolkit::detail
