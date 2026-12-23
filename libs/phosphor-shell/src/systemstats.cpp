// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#include <PhosphorShell/SystemStats.h>
#include <PhosphorShell/SystemStatsReader.h>
#include <QThread>
#include <algorithm>
#include <limits>
#include <memory>
#include <utility>

namespace PhosphorShell {
namespace {
constexpr unsigned long kSampleGraceMs = 500;
}
// Owns everything that a sample needs, so a sample never touches SystemStats.
class SystemStatsWorker : public QObject
{
    Q_OBJECT
public:
    SystemStatsWorker(QString procRoot, QString sysRoot)
        : m_procRoot(std::move(procRoot))
        , m_sysRoot(std::move(sysRoot))
    {
    }
    void sample(quint64 generation, bool resetRates)
    {
        if (!m_reader)
            m_reader = std::make_unique<SystemStatsReader>(m_procRoot, m_sysRoot);
        if (resetRates)
            m_reader->resetRates();
        Q_EMIT sampled(generation, m_reader->sample());
    }
Q_SIGNALS:
    void sampled(quint64 generation, const QVariantMap& value);

private:
    const QString m_procRoot;
    const QString m_sysRoot;
    std::unique_ptr<SystemStatsReader> m_reader;
};
SystemStats::SystemStats(QObject* parent)
    : SystemStats(QStringLiteral("/proc"), QStringLiteral("/sys"), parent)
{
}
SystemStats::SystemStats(const QString& procRoot, const QString& sysRoot, QObject* parent)
    : QObject(parent)
    , m_thread(new QThread)
    , m_worker(new SystemStatsWorker(procRoot, sysRoot))
{
    m_clock.start();
    m_worker->moveToThread(m_thread.get());
    connect(m_worker, &QObject::destroyed, m_thread.get(), &QThread::quit, Qt::DirectConnection);
    connect(m_worker, &SystemStatsWorker::sampled, this, [this](quint64 generation, const QVariantMap& value) {
        m_busy = false;
        if (generation != m_generation) {
            requestSample();
            return;
        }
        if (active() && !m_paused)
            acceptSample(value);
    });
    connect(&m_timer, &QTimer::timeout, this, &SystemStats::requestSample);
    m_thread->setObjectName(QStringLiteral("SystemStatsCollector"));
    m_thread->start();
}
SystemStats::~SystemStats()
{
    m_timer.stop();
    m_worker->disconnect(this);
    // The worker closes the driver interface in its destructor, so it goes first,
    // and the thread ends after it.
    m_worker->deleteLater();
    // A sample takes some milliseconds. But a driver that hangs keeps a read or
    // a query in the kernel, and this is the GUI thread, also when the shell
    // reloads. Thus the wait has a limit. After it, the thread stays alone and
    // deletes itself when it ends.
    if (!m_thread->wait(kSampleGraceMs)) {
        QThread* const thread = m_thread.release();
        connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        if (thread->isFinished())
            thread->deleteLater();
    }
}
void SystemStats::watch(QObject* consumer, bool enabled)
{
    if (!consumer || m_consumers.contains(consumer) == enabled)
        return;
    const bool wasActive = active();
    if (enabled) {
        m_consumers.insert(consumer, connect(consumer, &QObject::destroyed, this, [this, consumer] {
                               watch(consumer, false);
                           }));
    } else {
        disconnect(m_consumers.take(consumer));
    }
    if (active() != wasActive) {
        Q_EMIT activeChanged();
        reconfigure();
    }
}
void SystemStats::setPaused(bool value)
{
    if (m_paused == value)
        return;
    m_paused = value;
    Q_EMIT pausedChanged();
    reconfigure();
}
void SystemStats::setInterval(int value)
{
    const int bounded = std::clamp(value, 1000, 10000);
    if (m_interval == bounded)
        return;
    m_interval = bounded;
    Q_EMIT intervalChanged();
    // The sampling goes on: a new start would show as a gap.
    if (m_timer.isActive())
        m_timer.start(m_interval);
}
void SystemStats::reconfigure()
{
    ++m_generation;
    m_resetRates = true;
    m_resumed = true;
    m_timer.stop();
    if (active() && !m_paused) {
        m_timer.start(m_interval);
        requestSample();
    }
}
void SystemStats::requestSample()
{
    if (m_busy || m_paused || !active())
        return;
    m_busy = true;
    const auto generation = m_generation;
    const bool reset = std::exchange(m_resetRates, false);
    QMetaObject::invokeMethod(
        m_worker,
        [worker = m_worker, generation, reset] {
            worker->sample(generation, reset);
        },
        Qt::QueuedConnection);
}
void SystemStats::acceptSample(const QVariantMap& value)
{
    if (m_snapshot != value) {
        m_snapshot = value;
        Q_EMIT changed();
    }
    static const QString kCpu = QStringLiteral("cpu");
    static const QString kUsage = QStringLiteral("usage");
    static const QString kMemory = QStringLiteral("memory");
    static const QString kUsed = QStringLiteral("used");
    static const QString kNetwork = QStringLiteral("network");
    static const QString kDown = QStringLiteral("down");
    static const QString kUp = QStringLiteral("up");
    static const QString kUpload = QStringLiteral("upload");
    static const QString kGpus = QStringLiteral("gpus");
    static const QString kId = QStringLiteral("id");
    static const QString kStorage = QStringLiteral("storage");
    static const QString kDrives = QStringLiteral("drives");
    static const QString kMount = QStringLiteral("mount");

    const auto cpuMap = value.value(kCpu).toMap();
    const auto memMap = value.value(kMemory).toMap();
    const auto netMap = value.value(kNetwork).toMap();
    QVariantMap metrics{{kCpu, cpuMap.value(kUsage, -1.0)},
                        {kMemory, memMap.value(kUsed, -1.0)},
                        {kNetwork, netMap.value(kDown, -1.0)},
                        {kUpload, netMap.value(kUp, -1.0)}};
    for (const auto& v : value.value(kGpus).toList()) {
        const auto gpu = v.toMap();
        metrics[QStringLiteral("gpu:") + gpu.value(kId).toString()] = gpu.value(kUsage, -1.0);
    }
    const auto drives = value.value(kStorage).toMap().value(kDrives).toList();
    double storage = -1;
    for (const auto& v : drives) {
        const auto drive = v.toMap();
        if (drive.value(kMount).toString() == QLatin1String("/"))
            storage = drive.value(kUsage, -1.0).toDouble();
    }
    metrics[kStorage] = storage;
    const auto now = m_clock.elapsed();
    m_history.append({now, std::exchange(m_resumed, false), metrics});
    while (!m_history.isEmpty() && (m_history.first().time < now - 900000 || m_history.size() > 1000))
        m_history.removeFirst();
    m_revision = m_revision == std::numeric_limits<int>::max() ? 0 : m_revision + 1;
    Q_EMIT sampled();
}
QVariantList SystemStats::history(const QString& metric, int minutes) const
{
    QVariantList result;
    if (m_history.isEmpty())
        return result;
    const qint64 span = std::clamp(minutes, 1, 15) * 60000;
    const auto end = m_history.last().time, start = end - span;
    // Bound plot complexity even at a one-second refresh. Track min/max pairs
    // per time bucket in scalar state without per-bucket heap allocations.
    const qint64 bucketWidth = std::max<qint64>(1000, span / 90);
    qint64 previousTime = -1;
    qint64 bucket = -1;
    bool hasPending = false;
    int sampleIdx = 0;
    int minIdx = 0;
    int maxIdx = 0;
    qint64 minTime = 0;
    double minVal = 0.0;
    qint64 maxTime = 0;
    double maxVal = 0.0;
    static const QString kX = QStringLiteral("x");
    static const QString kValue = QStringLiteral("value");
    auto append = [&](qint64 time, double value) {
        result.append(QVariantMap{{kX, std::clamp(double(time - start) / span, 0.0, 1.0)}, {kValue, value}});
    };
    auto flush = [&] {
        if (!hasPending)
            return;
        if (minIdx == maxIdx) {
            append(minTime, minVal);
        } else if (minTime <= maxTime) {
            append(minTime, minVal);
            append(maxTime, maxVal);
        } else {
            append(maxTime, maxVal);
            append(minTime, minVal);
        }
        hasPending = false;
    };
    for (const auto& frame : m_history) {
        if (frame.time < start)
            continue;
        ++sampleIdx;
        const auto value = frame.values.value(metric, -1.0).toDouble();
        // A pause shows as a gap. So does a stall: the longest interval is 10 s.
        const bool resumed = previousTime >= 0 && (frame.resumed || frame.time - previousTime > 25000);
        const auto nextBucket = (frame.time - start) / bucketWidth;
        if (nextBucket != bucket || value < 0 || resumed)
            flush();
        if (resumed)
            append(frame.time - 1, -1);
        if (value < 0) {
            append(frame.time, -1);
        } else if (!hasPending) {
            hasPending = true;
            minIdx = maxIdx = sampleIdx;
            minTime = maxTime = frame.time;
            minVal = maxVal = value;
        } else {
            if (value < minVal) {
                minVal = value;
                minTime = frame.time;
                minIdx = sampleIdx;
            }
            if (value > maxVal) {
                maxVal = value;
                maxTime = frame.time;
                maxIdx = sampleIdx;
            }
        }
        bucket = nextBucket;
        previousTime = frame.time;
    }
    flush();
    if (!result.isEmpty() && result.last().toMap().value(kX).toDouble() < 1)
        append(end, m_history.last().values.value(metric, -1.0).toDouble());
    return result;
}
}
#include "systemstats.moc"
