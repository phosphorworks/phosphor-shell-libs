// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceSession/SessionHost.h>
#include <PhosphorServiceSession/SessionStore.h>

#include <QDBusConnection>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QScopeGuard>
#include <QTest>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <new>

using PhosphorServiceSession::SessionAction;
using PhosphorServiceSession::SessionAvailability;
using PhosphorServiceSession::SessionHost;
using PhosphorServiceSession::SessionStore;
using PhosphorServiceSession::SleepTransition;

#if defined(__SANITIZE_ADDRESS__)
#define SESSION_BENCH_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define SESSION_BENCH_UNDER_ASAN 1
#endif
#endif

namespace {

#if !defined(SESSION_BENCH_UNDER_ASAN)
thread_local bool g_trackAllocs = false;
thread_local uint64_t g_allocCount = 0;
thread_local uint64_t g_allocBytes = 0;

struct AllocScope
{
    uint64_t count = 0;
    uint64_t bytes = 0;

    AllocScope()
    {
        g_allocCount = 0;
        g_allocBytes = 0;
        g_trackAllocs = true;
    }

    ~AllocScope()
    {
        g_trackAllocs = false;
        count = g_allocCount;
        bytes = g_allocBytes;
    }

    void finish()
    {
        g_trackAllocs = false;
        count = g_allocCount;
        bytes = g_allocBytes;
    }
};
#endif

} // namespace

#if !defined(SESSION_BENCH_UNDER_ASAN)
#if defined(__GNUC__) && !defined(__clang__)
#define SESSION_BENCH_NOINLINE __attribute__((noinline))
#else
#define SESSION_BENCH_NOINLINE
#endif

SESSION_BENCH_NOINLINE void* operator new(std::size_t size)
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    void* ptr = std::malloc(size == 0 ? 1 : size);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

SESSION_BENCH_NOINLINE void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

SESSION_BENCH_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    return std::malloc(size == 0 ? 1 : size);
}

SESSION_BENCH_NOINLINE void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return ::operator new(size, std::nothrow);
}

SESSION_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

SESSION_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return ::operator new(size, alignment);
}

SESSION_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

SESSION_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment,
                                            const std::nothrow_t&) noexcept
{
    return ::operator new(size, alignment, std::nothrow);
}

SESSION_BENCH_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

SESSION_BENCH_NOINLINE void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

SESSION_BENCH_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

SESSION_BENCH_NOINLINE void operator delete[](void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

SESSION_BENCH_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

SESSION_BENCH_NOINLINE void operator delete[](void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

SESSION_BENCH_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}

SESSION_BENCH_NOINLINE void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class TestSessionBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void capabilityGettersScanBurst()
    {
        const QDBusConnection disconnected{QString()};
        SessionHost host(disconnected, QStringLiteral("org.example.login1"));

        quint64 acc = 0;
        QBENCHMARK {
            for (int i = 0; i < 10000; ++i) {
                acc += static_cast<quint64>(host.canPowerOff());
                acc += static_cast<quint64>(host.canReboot());
                acc += static_cast<quint64>(host.canHalt());
                acc += static_cast<quint64>(host.canSuspend());
                acc += static_cast<quint64>(host.canHibernate());
                acc += static_cast<quint64>(host.canHybridSleep());
                acc += static_cast<quint64>(host.canSuspendThenHibernate());
                acc += static_cast<quint64>(host.interactive());
            }
        }
        QVERIFY(acc > 0);
    }

    void prepareForSleepSlotBurst()
    {
        QLoggingCategory::setFilterRules(QStringLiteral("phosphor.service.session.host.warning=false"));
        const auto restoreLogs = qScopeGuard([]() {
            QLoggingCategory::setFilterRules(QString());
        });

        const QDBusConnection disconnected{QString()};
        SessionHost host(disconnected, QStringLiteral("org.example.login1"));

        quint64 edges = 0;
        QObject::connect(&host, &SessionHost::prepareForSleep, this, [&edges](bool) {
            ++edges;
        });

        QBENCHMARK {
            for (int i = 0; i < 1000; ++i) {
                QMetaObject::invokeMethod(&host, "onPrepareForSleep", Qt::DirectConnection, Q_ARG(bool, (i & 1) == 0));
            }
        }
        QVERIFY(edges > 0);
    }

    void capabilityGettersAllocs()
    {
#if defined(SESSION_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        const QDBusConnection disconnected{QString()};
        // Verify cross-DSO operator new interposition observes library heap allocations.
        {
            AllocScope baseline;
            SessionHost probe(disconnected, QStringLiteral("org.example.login1"));
            baseline.finish();
            QCOMPARE(probe.interactive(), true);
            QVERIFY2(baseline.count > 0, "Cross-DSO allocation counter did not observe library heap allocations");
        }

        SessionHost host(disconnected, QStringLiteral("org.example.login1"));

        quint64 acc = 0;
        AllocScope scope;
        for (int i = 0; i < 10000; ++i) {
            acc += static_cast<quint64>(host.canPowerOff());
            acc += static_cast<quint64>(host.canReboot());
            acc += static_cast<quint64>(host.canHalt());
            acc += static_cast<quint64>(host.canSuspend());
            acc += static_cast<quint64>(host.canHibernate());
            acc += static_cast<quint64>(host.canHybridSleep());
            acc += static_cast<quint64>(host.canSuspendThenHibernate());
            acc += static_cast<quint64>(host.interactive());
        }
        scope.finish();
        QCOMPARE(acc, uint64_t(10000));
        qInfo("BENCH capabilityGettersScan (10000 scans): allocs=%llu bytes=%llu",
              static_cast<unsigned long long>(scope.count), static_cast<unsigned long long>(scope.bytes));
        QCOMPARE(scope.count, uint64_t(0));
#endif
    }

    void storeParseAndHandshakeBurst()
    {
        SessionStore store;
        const std::array<QStringView, 5> replies = {u"yes", u"no", u"na", u"challenge", u"unknown"};

        quint64 acc = 0;
        QBENCHMARK {
            for (int i = 0; i < 2000; ++i) {
                const uint32_t epoch = store.beginCapabilityRefresh();
                for (std::size_t a = 0; a < PhosphorServiceSession::kSessionActionCount; ++a) {
                    const SessionAvailability avail =
                        SessionStore::parseAvailability(replies[(i + a) % replies.size()]);
                    acc += store.applyCapabilityReply(epoch, static_cast<SessionAction>(a), avail) ? 1u : 0u;
                }
                const uint32_t gen = store.beginSleepInhibitorRequest();
                if (gen != 0) {
                    (void)store.completeSleepInhibitorRequest(gen, true);
                }
                const SleepTransition s1 = store.onPrepareForSleep(true);
                const SleepTransition s2 = store.onAllowSleep();
                const SleepTransition s3 = store.onPrepareForSleep(false);
                acc += (s1.emitAboutToSleep ? 1u : 0u) + (s2.releaseSleepInhibitor ? 1u : 0u)
                    + (s3.retakeSleepInhibitor ? 1u : 0u);
            }
        }
        QVERIFY(acc > 0);
    }

    void storeHotPathAllocs()
    {
#if defined(SESSION_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        const QDBusConnection disconnected{QString()};
        {
            AllocScope baseline;
            SessionHost probe(disconnected, QStringLiteral("org.example.login1"));
            baseline.finish();
            QCOMPARE(probe.interactive(), true);
            QVERIFY2(baseline.count > 0, "Cross-DSO allocation counter did not observe library heap allocations");
        }

        SessionStore store;
        const std::array<QStringView, 5> replies = {u"yes", u"no", u"na", u"challenge", u"unknown"};

        quint64 capChanges = 0;
        quint64 sleepSteps = 0;
        AllocScope scope;
        for (int i = 0; i < 2000; ++i) {
            const uint32_t epoch = store.beginCapabilityRefresh();
            for (std::size_t a = 0; a < PhosphorServiceSession::kSessionActionCount; ++a) {
                const SessionAvailability avail = SessionStore::parseAvailability(replies[(i + a) % replies.size()]);
                capChanges += store.applyCapabilityReply(epoch, static_cast<SessionAction>(a), avail) ? 1u : 0u;
            }
            const uint32_t gen = store.beginSleepInhibitorRequest();
            if (gen != 0) {
                (void)store.completeSleepInhibitorRequest(gen, true);
            }
            const SleepTransition s1 = store.onPrepareForSleep(true);
            const SleepTransition s2 = store.onAllowSleep();
            const SleepTransition s3 = store.onPrepareForSleep(false);
            sleepSteps += (s1.emitAboutToSleep ? 1u : 0u) + (s2.releaseSleepInhibitor ? 1u : 0u)
                + (s3.retakeSleepInhibitor ? 1u : 0u);
        }
        scope.finish();
        QCOMPARE(capChanges, uint64_t(13999));
        QCOMPARE(sleepSteps, uint64_t(6000));
        qInfo("BENCH storeParseAndHandshake (2000 cycles): allocs=%llu bytes=%llu",
              static_cast<unsigned long long>(scope.count), static_cast<unsigned long long>(scope.bytes));
        QCOMPARE(scope.count, uint64_t(0));
#endif
    }
};

QTEST_GUILESS_MAIN(TestSessionBenchmark)
#include "test_session_benchmark.moc"
