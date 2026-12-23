// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "monitorworker.h"

#ifdef PHOSPHORSERVICEBRIGHTNESS_HAVE_DDCUTIL
#include "ddccontroller.h"
#endif

#include <QCoreApplication>
#include <QMutexLocker>
#include <QThread>

#include <utility>

namespace PhosphorServiceBrightness {

namespace {
constexpr unsigned long kCallGraceMs = 1000;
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
    auto* worker = new MonitorWorker(std::move(backend));
    if (QCoreApplication* app = QCoreApplication::instance()) {
        // Direct: stop() must run now, on the thread that ends the application.
        // A queued call would wait behind the call that hangs.
        connect(
            app, &QObject::destroyed, worker,
            [worker] {
                worker->stop();
            },
            Qt::DirectConnection);
    }
    return worker;
}

MonitorWorker::MonitorWorker(std::unique_ptr<MonitorBackend> backend)
    : m_backend(std::move(backend))
    , m_thread(new QThread)
{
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
        m_thread->wait(kCallGraceMs);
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
    quint64 number = 0;
    {
        const QMutexLocker locker(&m_requestMutex);
        m_probePending = false;
        number = m_probeNumber;
    }
    if (!ensureBackend()) {
        return;
    }
    const QList<MonitorReading> monitors = m_backend->probe(m_stopping);
    if (!m_stopping.load()) {
        Q_EMIT probed(number, monitors);
    }
}

void MonitorWorker::applyBrightness(const QString& id)
{
    int value = 0;
    {
        const QMutexLocker locker(&m_requestMutex);
        value = m_pendingBrightness.take(id);
    }
    if (!ensureBackend()) {
        return;
    }
    const std::optional<int> brightness = m_backend->setBrightness(id, value);
    if (brightness && !m_stopping.load()) {
        Q_EMIT brightnessRead(id, *brightness);
    }
}

bool MonitorWorker::ensureBackend()
{
    if (m_stopping.load()) {
        return false;
    }
    if (m_backendState == BackendState::New) {
        m_backendState = m_backend->initialize() ? BackendState::Ready : BackendState::Failed;
    }
    return m_backendState == BackendState::Ready && !m_stopping.load();
}

} // namespace PhosphorServiceBrightness
