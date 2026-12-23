// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "monitorbackend.h"

#include <QHash>
#include <QMutex>
#include <QObject>

#include <atomic>
#include <memory>

QT_BEGIN_NAMESPACE
class QThread;
QT_END_NAMESPACE

namespace PhosphorServiceBrightness {

/**
 * @brief The one thread that talks to the external monitors.
 *
 * All `BrightnessHost` objects of a process share one worker, because the state
 * of libddcutil belongs to the process. A host only posts requests and receives
 * signals. It never waits for the thread, so a monitor that does not answer
 * cannot stop the thread of the host.
 *
 * The worker and its thread live until the process ends, and nothing destroys
 * them. When the application object goes away, the thread gets the request to
 * end. A thread that hangs at that time stays as it is.
 */
class MonitorWorker : public QObject
{
    Q_OBJECT

public:
    /// The worker for the real monitors. Null in a build without libddcutil.
    [[nodiscard]] static MonitorWorker* shared();
    /// Start a worker with a backend of its own. Call it on the thread of the
    /// application object. The worker is never destroyed.
    [[nodiscard]] static MonitorWorker* create(std::unique_ptr<MonitorBackend> backend);

    /// Ask for the state of all monitors. Returns the number of the probe that
    /// answers. Requests that come before a probe starts share that probe.
    [[nodiscard]] quint64 requestProbe();
    /// Ask for a new brightness. The worker does it also when the caller is
    /// gone by then. While a request for a monitor waits, a newer one replaces
    /// its value, so a slider does not leave a queue of old values. The end of
    /// the application drops a request that still waits.
    void requestBrightness(const QString& id, int value);

Q_SIGNALS:
    void probed(quint64 number, const QList<PhosphorServiceBrightness::MonitorReading>& monitors);
    void brightnessRead(const QString& id, int brightness);

private:
    enum class BackendState {
        New,
        Ready,
        Failed,
    };

    explicit MonitorWorker(std::unique_ptr<MonitorBackend> backend);
    ~MonitorWorker() override;

    void stop();
    // The functions below run on the worker thread.
    void probe();
    void applyBrightness(const QString& id);
    bool ensureBackend();

    const std::unique_ptr<MonitorBackend> m_backend;
    QThread* const m_thread;
    std::atomic<BackendState> m_backendState = BackendState::New; // only the worker thread writes it
    std::atomic_bool m_stopping = false;

    QMutex m_requestMutex; // guards the members below
    quint64 m_probeNumber = 0;
    bool m_probePending = false;
    QHash<QString, int> m_pendingBrightness; // id -> newest value
};

} // namespace PhosphorServiceBrightness
