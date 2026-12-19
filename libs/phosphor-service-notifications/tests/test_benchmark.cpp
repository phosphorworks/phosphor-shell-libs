// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Benchmark for phosphor-service-notifications. Measures CPU time and heap
// allocation counts on representative NotificationServer and NotificationModel
// workloads: notify/close churn with expiry timers, in-place replaces_id
// updates, batch pause/resume, and model role reads.

#include <PhosphorServiceNotifications/Notification.h>
#include <PhosphorServiceNotifications/NotificationModel.h>
#include <PhosphorServiceNotifications/NotificationServer.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusServer>
#include <QDeadlineTimer>
#include <QStringList>
#include <QTest>
#include <QVariantMap>

#include <chrono>
#include <cstdlib>
#include <memory>
#include <new>
#include <vector>

using namespace PhosphorServiceNotifications;

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_NOTIF_BENCH_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_NOTIF_BENCH_ASAN 1
#else
#define PHOSPHOR_NOTIF_BENCH_ASAN 0
#endif
#else
#define PHOSPHOR_NOTIF_BENCH_ASAN 0
#endif

namespace {

#if !PHOSPHOR_NOTIF_BENCH_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
thread_local std::size_t t_allocBytes = 0;
#endif

struct AllocScope
{
    AllocScope()
    {
#if !PHOSPHOR_NOTIF_BENCH_ASAN
        t_allocCount = 0;
        t_allocBytes = 0;
        t_countAllocs = true;
#endif
    }
    ~AllocScope()
    {
#if !PHOSPHOR_NOTIF_BENCH_ASAN
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const
    {
#if !PHOSPHOR_NOTIF_BENCH_ASAN
        return t_allocCount;
#else
        return 0;
#endif
    }
    [[nodiscard]] std::size_t bytes() const
    {
#if !PHOSPHOR_NOTIF_BENCH_ASAN
        return t_allocBytes;
#else
        return 0;
#endif
    }
};

void logBench(const char* name, int items, long long us, const AllocScope& allocs)
{
#if !PHOSPHOR_NOTIF_BENCH_ASAN
    qInfo("[bench] %s (%d items): %lld us, %zu allocs, %zu bytes", name, items, us, allocs.count(), allocs.bytes());
#else
    Q_UNUSED(allocs)
    qInfo("[bench] %s (%d items): %lld us, allocs n/a (ASan)", name, items, us);
#endif
}

constexpr int kBatchSize = 200;

} // namespace

#if !PHOSPHOR_NOTIF_BENCH_ASAN
void* operator new(std::size_t size)
{
    if (t_countAllocs) {
        ++t_allocCount;
        t_allocBytes += size;
    }
    if (size == 0)
        size = 1;
    void* ptr = std::malloc(size);
    if (!ptr)
        std::abort();
    return ptr;
}

void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (t_countAllocs) {
        ++t_allocCount;
        t_allocBytes += size;
    }
    const std::size_t align = static_cast<std::size_t>(alignment);
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr)
        std::abort();
    return ptr;
}

void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class NotificationsBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void benchmarkNotifyCloseChurn();
    void benchmarkReplaceInPlace();
    void benchmarkPauseResumeBatch();
    void benchmarkModelHotRoleReads();

private:
    std::unique_ptr<NotificationServer> makeServer();

    std::unique_ptr<QDBusServer> m_peer;
    int m_connCounter = 0;
};

void NotificationsBenchmark::initTestCase()
{
    m_peer = std::make_unique<QDBusServer>(QStringLiteral("unix:tmpdir=/tmp"));
    m_peer->setAnonymousAuthenticationAllowed(true);
}

std::unique_ptr<NotificationServer> NotificationsBenchmark::makeServer()
{
    const QString name = QStringLiteral("phosphor-notif-bench-%1").arg(m_connCounter++);
    QDBusConnection client = QDBusConnection::connectToPeer(m_peer->address(), name);
    QDeadlineTimer deadline(2000);
    while (!client.isConnected() && !deadline.hasExpired())
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    return std::make_unique<NotificationServer>(client, NotificationServer::serviceName());
}

void NotificationsBenchmark::benchmarkNotifyCloseChurn()
{
    auto server = makeServer();
    NotificationModel model;
    model.setServer(server.get());

    const QString app = QStringLiteral("BenchApp");
    const QString icon = QStringLiteral("dialog-information");
    const QString summary = QStringLiteral("Incoming update");
    const QString body = QStringLiteral("Payload body text");
    const QStringList actions = {QStringLiteral("default"), QStringLiteral("Open")};
    const QVariantMap hints;

    std::vector<uint> ids;
    ids.reserve(kBatchSize);

    // Warm up caches and container capacities.
    for (int i = 0; i < kBatchSize; ++i)
        ids.push_back(server->Notify(app, 0, icon, summary, body, actions, hints, 5000));
    QCOMPARE(model.rowCount(), kBatchSize);
    for (uint id : ids)
        server->CloseNotification(id);
    QCOMPARE(model.rowCount(), 0);
    QCoreApplication::processEvents();
    ids.clear();

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < kBatchSize; ++i)
            ids.push_back(server->Notify(app, 0, icon, summary, body, actions, hints, 5000));
        for (uint id : ids)
            server->CloseNotification(id);
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("notifyCloseChurn", kBatchSize, static_cast<long long>(us), allocs);
        ids.clear();
        QCoreApplication::processEvents();
    }

    QBENCHMARK {
        for (int i = 0; i < kBatchSize; ++i)
            ids.push_back(server->Notify(app, 0, icon, summary, body, actions, hints, 5000));
        for (uint id : ids)
            server->CloseNotification(id);
        ids.clear();
        QCoreApplication::processEvents();
    }
    QCOMPARE(model.rowCount(), 0);
    QVERIFY(server->store().isEmpty());
}

void NotificationsBenchmark::benchmarkReplaceInPlace()
{
    auto server = makeServer();
    NotificationModel model;
    model.setServer(server.get());

    const QString app = QStringLiteral("BenchApp");
    const QString icon = QStringLiteral("dialog-information");
    const QString summaryA = QStringLiteral("Progress 50%");
    const QString summaryB = QStringLiteral("Progress 75%");
    const QString body = QStringLiteral("Transferring files");
    const QStringList actions;
    const QVariantMap hints;

    std::vector<uint> ids;
    ids.reserve(kBatchSize);
    for (int i = 0; i < kBatchSize; ++i)
        ids.push_back(server->Notify(app, 0, icon, summaryA, body, actions, hints, 5000));

    // Warm up.
    for (uint id : ids)
        server->Notify(app, id, icon, summaryB, body, actions, hints, 5000);

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        for (uint id : ids)
            server->Notify(app, id, icon, summaryA, body, actions, hints, 5000);
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("replaceInPlace", kBatchSize, static_cast<long long>(us), allocs);
    }

    bool flip = false;
    QBENCHMARK {
        const QString& sum = flip ? summaryA : summaryB;
        flip = !flip;
        for (uint id : ids)
            server->Notify(app, id, icon, sum, body, actions, hints, 5000);
    }
    QCOMPARE(model.rowCount(), kBatchSize);
    QCOMPARE(server->store().liveCount(), static_cast<uint32_t>(kBatchSize));
}

void NotificationsBenchmark::benchmarkPauseResumeBatch()
{
    auto server = makeServer();

    const QString app = QStringLiteral("BenchApp");
    const QString summary = QStringLiteral("Pausable toast");
    std::vector<uint> ids;
    ids.reserve(kBatchSize);
    for (int i = 0; i < kBatchSize; ++i)
        ids.push_back(server->Notify(app, 0, {}, summary, {}, {}, {}, 10000 + i * 10));

    // Warm up.
    for (uint id : ids)
        server->setExpiryPaused(id, true, QStringLiteral("reader"));
    for (uint id : ids)
        server->setExpiryPaused(id, false, QStringLiteral("reader"));

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        for (uint id : ids)
            server->setExpiryPaused(id, true, QStringLiteral("reader"));
        for (uint id : ids)
            server->setExpiryPaused(id, false, QStringLiteral("reader"));
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("pauseResumeBatch", kBatchSize, static_cast<long long>(us), allocs);
    }

    QBENCHMARK {
        for (uint id : ids)
            server->setExpiryPaused(id, true, QStringLiteral("reader"));
        for (uint id : ids)
            server->setExpiryPaused(id, false, QStringLiteral("reader"));
    }
    QCOMPARE(server->store().liveCount(), static_cast<uint32_t>(kBatchSize));
    QCOMPARE(server->store().activeExpiryCount(), static_cast<uint32_t>(kBatchSize));
}

void NotificationsBenchmark::benchmarkModelHotRoleReads()
{
    auto server = makeServer();
    NotificationModel model;
    model.setServer(server.get());

    const QString app = QStringLiteral("BenchApp");
    const QString summary = QStringLiteral("Read benchmark");
    for (int i = 0; i < kBatchSize; ++i)
        server->Notify(app, 0, {}, summary, {}, {}, {}, 0);

    quint64 sink = 0;
    auto readAll = [&]() {
        for (int row = 0; row < kBatchSize; ++row) {
            const QModelIndex idx = model.index(row);
            sink += model.data(idx, NotificationModel::IdRole).toUInt();
            sink += static_cast<quint64>(model.data(idx, NotificationModel::UrgencyRole).toInt());
            sink += model.data(idx, NotificationModel::ResidentRole).toBool() ? 1u : 0u;
            sink += static_cast<quint64>(model.data(idx, NotificationModel::ExpireTimeoutRole).toInt());
            sink += static_cast<quint64>(model.data(idx, NotificationModel::ValueRole).toInt());
        }
    };

    readAll(); // warm up

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        readAll();
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("modelHotRoleReads", kBatchSize, static_cast<long long>(us), allocs);
    }

    QBENCHMARK {
        readAll();
    }
    QVERIFY(sink != 0);
}

QTEST_GUILESS_MAIN(NotificationsBenchmark)
#include "test_benchmark.moc"
