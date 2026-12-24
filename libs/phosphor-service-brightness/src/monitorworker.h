// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "monitorbackend.h"

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QTimer>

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
 * The worker searches for the monitors again when the screens of the application
 * change. It also does so when a new host asks, if the outputs are not the same
 * as at the last search or if a monitor that answered before is silent. A search
 * takes seconds, so it has no other cause.
 *
 * The worker and its thread live until the process ends, and nothing destroys
 * them. When the application object goes away, the thread gets the request to
 * end. A thread that hangs at that time stays as it is.
 */
class MonitorWorker : public QObject
{
    Q_OBJECT

public:
    struct Delays
    {
        /// From the last change of the screens to the search. One plug gives
        /// more than one change, and a new monitor needs time to answer.
        int settleMs = 1000;
        /// To the next search when a new monitor does not answer yet.
        int retryMs = 4000;
        /// How long the end of the application waits for a search. libddcutil
        /// cannot cancel one, and its exit handler waits for the lock that the
        /// search holds. That handler then frees the state that the search uses.
        /// Thus a shorter time here ends in a crash, not in a faster exit.
        int searchGraceMs = 10000;
    };

    /// The worker for the real monitors. Null in a build without libddcutil.
    [[nodiscard]] static MonitorWorker* shared();
    /// Start a worker with a backend of its own. Call it on the thread of the
    /// application object. The worker is never destroyed.
    [[nodiscard]] static MonitorWorker* create(std::unique_ptr<MonitorBackend> backend, Delays delays);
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
    /// @p monitors has every connected monitor. @p number is the newest probe that
    /// a host asked for and that has started.
    void probed(quint64 number, const QList<PhosphorServiceBrightness::MonitorReading>& monitors);
    void brightnessRead(const QString& id, int brightness);
    /// The monitor did not confirm the brightness of the newest request. A
    /// `brightnessRead` with the level of the monitor comes first, when it answers.
    void brightnessRefused(const QString& id);

private Q_SLOTS:
    // Runs on the worker thread.
    void onScreensChanged();

private:
    enum class BackendState {
        New,
        Ready,
        Failed,
    };

    MonitorWorker(std::unique_ptr<MonitorBackend> backend, Delays delays);
    ~MonitorWorker() override;

    void stop();
    // The functions below run on the worker thread.
    void probe();
    void look(bool screensChanged);
    void detect();
    enum class Retry {
        SilentOrMissing,
        Missing,
    };
    // Returns true when a monitor that answered before is silent.
    bool readMonitors(Retry retry);
    void applyBrightness(const QString& id);
    bool ensureBackend();

    const std::unique_ptr<MonitorBackend> m_backend;
    QThread* const m_thread;
    std::atomic<BackendState> m_backendState = BackendState::New; // only the worker thread writes it
    std::atomic_bool m_detecting = false;
    std::atomic_bool m_stopping = false;

    // Only the worker thread uses the members below.
    const Delays m_delays;
    QTimer m_searchTimer;
    MonitorOutputs m_outputs; // at the last search
    QHash<QString, QString> m_answeringMonitors; // id -> name, also while one is silent
    int m_missingMonitors = 0; // connected outputs that no search finds
    quint64 m_startedProbe = 0;
    int m_retriesLeft = 0;

    QMutex m_requestMutex; // guards the members below
    quint64 m_probeNumber = 0;
    bool m_probePending = false;
    QHash<QString, int> m_pendingBrightness; // id -> newest value
};

} // namespace PhosphorServiceBrightness
