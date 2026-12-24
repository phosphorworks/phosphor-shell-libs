// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "monitorworker.h"

#ifdef PHOSPHORSERVICEBRIGHTNESS_HAVE_DDCUTIL
#include "ddccontroller.h"
#endif

#include <QCoreApplication>
#include <QLoggingCategory>
#include <QMutexLocker>
#include <QThread>

#include <algorithm>
#include <utility>

Q_LOGGING_CATEGORY(lcMonitorWorker, "phosphor.service.brightness.monitors")

namespace PhosphorServiceBrightness {

namespace {
constexpr unsigned long kCallGraceMs = 1000;
constexpr int kSearchRetries = 2;
}

MonitorWorker* MonitorWorker::shared()
{
#ifdef PHOSPHORSERVICEBRIGHTNESS_HAVE_DDCUTIL
    static MonitorWorker* const worker = create(std::make_unique<DdcController>());
    return worker;
#else
    return nullptr;
#endif
}

MonitorWorker* MonitorWorker::create(std::unique_ptr<MonitorBackend> backend)
{
    return create(std::move(backend), Delays{});
}

MonitorWorker* MonitorWorker::create(std::unique_ptr<MonitorBackend> backend, Delays delays)
{
    auto* worker = new MonitorWorker(std::move(backend), delays);
    if (QCoreApplication* app = QCoreApplication::instance()) {
        // Direct: stop() must run now, on the thread that ends the application.
        // A queued call would wait behind the call that hangs.
        connect(
            app, &QObject::destroyed, worker,
            [worker] {
                worker->stop();
            },
            Qt::DirectConnection);
        // By name, because this library does not link Qt Gui. An application
        // without Qt Gui has no screens.
        if (app->metaObject()->indexOfSignal("screenAdded(QScreen*)") >= 0) {
            connect(app, SIGNAL(screenAdded(QScreen*)), worker, SLOT(onScreensChanged()), Qt::QueuedConnection);
            connect(app, SIGNAL(screenRemoved(QScreen*)), worker, SLOT(onScreensChanged()), Qt::QueuedConnection);
        }
    }
    return worker;
}

MonitorWorker::MonitorWorker(std::unique_ptr<MonitorBackend> backend, Delays delays)
    : m_backend(std::move(backend))
    , m_thread(new QThread)
    , m_delays(delays)
    , m_searchTimer(this) // a child moves to the thread with this object
{
    m_searchTimer.setSingleShot(true);
    connect(&m_searchTimer, &QTimer::timeout, this, [this] {
        look(true);
    });
    m_thread->setObjectName(QStringLiteral("MonitorWorker"));
    moveToThread(m_thread);
    m_thread->start();
}

MonitorWorker::~MonitorWorker() = default;

void MonitorWorker::stop()
{
    m_stopping.store(true);
    m_thread->quit();
    // The exit handler of libddcutil frees the state that a monitor call uses,
    // but only after a successful initialization. Thus give such a call a short
    // time to end. Never wait for an initialization, which can hang on the
    // system bus. With this order of the store and the load, the worker makes no
    // new call when the state is not Ready here. The thread is never destroyed:
    // to destroy a QThread that runs aborts the process.
    if (m_backendState.load() == BackendState::Ready) {
        m_thread->wait(m_detecting.load() ? static_cast<unsigned long>(m_delays.searchGraceMs) : kCallGraceMs);
    }
}

quint64 MonitorWorker::requestProbe()
{
    const QMutexLocker locker(&m_requestMutex);
    if (!m_probePending) {
        m_probePending = true;
        ++m_probeNumber;
        QMetaObject::invokeMethod(this, &MonitorWorker::probe, Qt::QueuedConnection);
    }
    return m_probeNumber;
}

void MonitorWorker::requestBrightness(const QString& id, int value)
{
    const QMutexLocker locker(&m_requestMutex);
    const bool waits = m_pendingBrightness.contains(id);
    m_pendingBrightness.insert(id, value);
    if (!waits) {
        QMetaObject::invokeMethod(
            this,
            [this, id] {
                applyBrightness(id);
            },
            Qt::QueuedConnection);
    }
}

void MonitorWorker::probe()
{
    {
        const QMutexLocker locker(&m_requestMutex);
        m_probePending = false;
        m_startedProbe = m_probeNumber;
    }
    look(false);
}

void MonitorWorker::onScreensChanged()
{
    m_retriesLeft = kSearchRetries;
    m_searchTimer.start(m_delays.settleMs);
}

void MonitorWorker::look(bool screensChanged)
{
    const bool wasReady = m_backendState == BackendState::Ready;
    if (!ensureBackend()) {
        return;
    }
    Retry retry = Retry::SilentOrMissing;
    // The start did a search of its own.
    if (wasReady) {
        // Read before the search, so that a change during it counts as new.
        const MonitorOutputs outputs = m_backend->outputs();
        const bool newOutputs = outputs != m_outputs;
        if (newOutputs) {
            m_retriesLeft = kSearchRetries;
            m_outputs = outputs;
        }
        // Without a change, the host first gets the monitors that answer. A search
        // for a silent one is then not repeated, or each new host would cost
        // three. But a search that misses a monitor must not remove it at once.
        if (!newOutputs && !screensChanged && (!readMonitors(Retry::SilentOrMissing) || m_searchTimer.isActive())) {
            return;
        }
        if (!newOutputs && !screensChanged) {
            m_retriesLeft = kSearchRetries;
            retry = Retry::Missing;
        }
        detect();
    }
    (void)readMonitors(retry);
}

void MonitorWorker::detect()
{
    m_detecting.store(true);
    // With this order of the store and the load, stop() gives the search its time
    // when the search starts.
    if (!m_stopping.load() && !m_backend->detect()) {
        qCDebug(lcMonitorWorker) << "a new search for monitors is not possible";
        m_retriesLeft = 0;
    }
    m_detecting.store(false);
}

bool MonitorWorker::readMonitors(Retry retryFor)
{
    if (m_stopping.load()) {
        return false;
    }
    std::optional<QList<MonitorReading>> monitors = m_backend->probe(m_stopping);
    if (!monitors || m_stopping.load()) {
        return false;
    }

    bool silent = false;
    QHash<QString, QString> answering;
    bool lost = false;
    for (const MonitorReading& monitor : std::as_const(*monitors)) {
        const auto known = m_answeringMonitors.constFind(monitor.id);
        const bool answeredBefore = known != m_answeringMonitors.cend() && *known == monitor.name;
        if (monitor.maxBrightness <= 0) {
            silent = true;
            lost = lost || answeredBefore;
        }
        if (monitor.maxBrightness > 0 || answeredBefore) {
            answering.insert(monitor.id, monitor.name);
        }
    }
    // An output is connected, but the search did not find its monitor. One that
    // still wakes up can fail to give its EDID.
    const int missing = std::max(0, m_outputs.connected - static_cast<int>(monitors->size()));
    const bool searchPending = m_searchTimer.isActive();
    const bool retry = !searchPending && m_retriesLeft > 0
        && (missing > m_missingMonitors || (silent && retryFor == Retry::SilentOrMissing));
    if (missing > m_missingMonitors && (retry || searchPending)) {
        // It is not known yet which monitor is gone, so none is.
        for (auto it = m_answeringMonitors.cbegin(); it != m_answeringMonitors.cend(); ++it) {
            const bool listed = std::any_of(monitors->cbegin(), monitors->cend(), [&it](const MonitorReading& monitor) {
                return monitor.id == it.key();
            });
            if (!listed) {
                monitors->append(MonitorReading{it.key(), it.value(), 0, 0});
                answering.insert(it.key(), it.value());
            }
        }
    }
    m_answeringMonitors = answering;
    if (retry) {
        --m_retriesLeft;
        m_searchTimer.start(m_delays.retryMs);
    } else if (!searchPending) {
        m_retriesLeft = 0;
        m_missingMonitors = missing;
    }
    Q_EMIT probed(m_startedProbe, *monitors);
    return lost;
}

void MonitorWorker::applyBrightness(const QString& id)
{
    int value = 0;
    {
        const QMutexLocker locker(&m_requestMutex);
        value = m_pendingBrightness.take(id);
    }
    const std::optional<int> brightness = ensureBackend() ? m_backend->setBrightness(id, value) : std::nullopt;
    if (m_stopping.load()) {
        return;
    }
    if (brightness) {
        Q_EMIT brightnessRead(id, *brightness);
    }
    if (brightness == value) {
        return;
    }
    {
        const QMutexLocker locker(&m_requestMutex);
        if (m_pendingBrightness.contains(id)) {
            return; // the newer request has its own answer
        }
    }
    Q_EMIT brightnessRefused(id);
}

bool MonitorWorker::ensureBackend()
{
    if (m_stopping.load()) {
        return false;
    }
    if (m_backendState == BackendState::New) {
        m_outputs = m_backend->outputs();
        switch (m_backend->initialize()) {
        case BackendStart::Started:
            m_backendState = BackendState::Ready;
            break;
        case BackendStart::NotYet:
            break;
        case BackendStart::Failed:
            m_backendState = BackendState::Failed;
            break;
        }
    }
    return m_backendState == BackendState::Ready && !m_stopping.load();
}

} // namespace PhosphorServiceBrightness
