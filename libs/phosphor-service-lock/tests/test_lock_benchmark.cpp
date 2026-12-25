// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "isessionlock.h"
#include "lockstatemachine.h"

#include <PhosphorServiceLock/IAuthenticator.h>
#include <PhosphorServiceLock/LockService.h>
#include <PhosphorServiceLock/LockStore.h>

#include <QTest>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <new>

using PhosphorServiceLock::IAuthenticator;
using PhosphorServiceLock::ISessionLock;
using PhosphorServiceLock::LockService;
using PhosphorServiceLock::LockStateMachine;
using PhosphorServiceLock::LockStore;
using PhosphorServiceLock::LockTransition;

#if defined(__SANITIZE_ADDRESS__)
#define LOCK_BENCH_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define LOCK_BENCH_UNDER_ASAN 1
#endif
#endif

namespace {

#if !defined(LOCK_BENCH_UNDER_ASAN)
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

class BenchSessionLock : public ISessionLock
{
public:
    void lock() override
    {
        ++lockCalls;
    }
    void unlockAndDestroy() override
    {
        ++unlockCalls;
        m_locked = false;
    }
    [[nodiscard]] bool isLocked() const override
    {
        return m_locked;
    }
    [[nodiscard]] bool isHeld() const override
    {
        return m_locked;
    }
    void grant()
    {
        m_locked = true;
        Q_EMIT locked();
    }

    int lockCalls = 0;
    int unlockCalls = 0;

private:
    bool m_locked = false;
};

class BenchAuthenticator : public IAuthenticator
{
public:
    void authenticate(const QString&, const QString&) override
    {
        ++calls;
    }
    void resolveSuccess()
    {
        Q_EMIT succeeded();
    }
    void resolveFailure(const QString& reason)
    {
        Q_EMIT failed(reason);
    }

    int calls = 0;
};

} // namespace

#if !defined(LOCK_BENCH_UNDER_ASAN)
#if defined(__GNUC__) && !defined(__clang__)
#define LOCK_BENCH_NOINLINE __attribute__((noinline))
#else
#define LOCK_BENCH_NOINLINE
#endif

LOCK_BENCH_NOINLINE void* operator new(std::size_t size)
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

LOCK_BENCH_NOINLINE void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

LOCK_BENCH_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    return std::malloc(size == 0 ? 1 : size);
}

LOCK_BENCH_NOINLINE void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return ::operator new(size, std::nothrow);
}

LOCK_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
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

LOCK_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return ::operator new(size, alignment);
}

LOCK_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

LOCK_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return ::operator new(size, alignment, std::nothrow);
}

LOCK_BENCH_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

LOCK_BENCH_NOINLINE void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

LOCK_BENCH_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

LOCK_BENCH_NOINLINE void operator delete[](void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

LOCK_BENCH_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

LOCK_BENCH_NOINLINE void operator delete[](void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

LOCK_BENCH_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}

LOCK_BENCH_NOINLINE void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class TestLockBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void stateMachineCycleBurst()
    {
        BenchSessionLock lock;
        BenchAuthenticator auth;
        LockStateMachine machine(&lock, &auth, QStringLiteral("benchuser"));
        const QString wrong = QStringLiteral("wrong");
        const QString right = QStringLiteral("right");
        const QString reason = QStringLiteral("denied");

        quint64 unlocks = 0;
        QObject::connect(&machine, &LockStateMachine::unlocked, this, [&unlocks]() {
            ++unlocks;
        });

        QBENCHMARK {
            for (int i = 0; i < 500; ++i) {
                machine.requestLock();
                lock.grant();
                machine.authenticate(wrong);
                auth.resolveFailure(reason);
                machine.authenticate(right);
                auth.resolveSuccess();
                machine.finishUnlock();
            }
        }
        QVERIFY(unlocks >= 500 && (unlocks % 500) == 0);
    }

    void lockServiceGetterBurst()
    {
        LockService service;
        quint64 acc = 0;
        QBENCHMARK {
            for (int i = 0; i < 10000; ++i) {
                acc += static_cast<quint64>(service.state()) + (service.isLocked() ? 1u : 0u);
            }
        }
        QCOMPARE(acc, uint64_t(0));
    }

    void lockServiceGetterAllocs()
    {
#if defined(LOCK_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        // Verify cross-DSO operator new interposition observes library heap allocations.
        {
            AllocScope baseline;
            LockService probe;
            baseline.finish();
            QCOMPARE(probe.isLocked(), false);
            QVERIFY2(baseline.count > 0, "Cross-DSO allocation counter did not observe library heap allocations");
        }

        LockService service;
        quint64 acc = 0;
        AllocScope scope;
        for (int i = 0; i < 10000; ++i) {
            acc += static_cast<quint64>(service.state()) + (service.isLocked() ? 1u : 0u);
        }
        scope.finish();
        QCOMPARE(acc, uint64_t(0));
        qInfo("BENCH lockServiceGetter (10000 scans): allocs=%llu bytes=%llu",
              static_cast<unsigned long long>(scope.count), static_cast<unsigned long long>(scope.bytes));
        QCOMPARE(scope.count, uint64_t(0));
#endif
    }

    void storeCycleBurst()
    {
        LockStore store(QStringLiteral("benchuser"));
        quint64 unlocks = 0;
        QBENCHMARK {
            for (int i = 0; i < 500; ++i) {
                (void)store.requestLock();
                (void)store.onCompositorLocked();
                const LockTransition a1 = store.beginAuthenticate();
                (void)store.onAuthFailed(a1.authGeneration);
                const LockTransition a2 = store.beginAuthenticate();
                (void)store.onAuthSucceeded(a2.authGeneration);
                if (store.finishUnlock().emitUnlocked) {
                    ++unlocks;
                }
            }
        }
        QVERIFY(unlocks >= 500 && (unlocks % 500) == 0);
    }

    void storeCycleAllocs()
    {
#if defined(LOCK_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        {
            AllocScope baseline;
            LockService probe;
            baseline.finish();
            QCOMPARE(probe.isLocked(), false);
            QVERIFY2(baseline.count > 0, "Cross-DSO allocation counter did not observe library heap allocations");
        }

        LockStore store(QStringLiteral("benchuser"));
        quint64 unlocks = 0;
        AllocScope scope;
        for (int i = 0; i < 500; ++i) {
            (void)store.requestLock();
            (void)store.onCompositorLocked();
            const LockTransition a1 = store.beginAuthenticate();
            (void)store.onAuthFailed(a1.authGeneration);
            const LockTransition a2 = store.beginAuthenticate();
            (void)store.onAuthSucceeded(a2.authGeneration);
            if (store.finishUnlock().emitUnlocked) {
                ++unlocks;
            }
        }
        scope.finish();
        QCOMPARE(unlocks, uint64_t(500));
        qInfo("BENCH storeCycleBurst (500 cycles): allocs=%llu bytes=%llu",
              static_cast<unsigned long long>(scope.count), static_cast<unsigned long long>(scope.bytes));
        QCOMPARE(scope.count, uint64_t(0));
#endif
    }
};

QTEST_GUILESS_MAIN(TestLockBenchmark)
#include "test_lock_benchmark.moc"
