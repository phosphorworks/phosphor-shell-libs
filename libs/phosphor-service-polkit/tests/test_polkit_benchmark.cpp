// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServicePolkit/PolkitAgent.h>
#include <PhosphorServicePolkit/PolkitStore.h>

#include "authenticationsession_p.h"

#include <QTest>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <new>

#if defined(__SANITIZE_ADDRESS__)
#define POLKIT_BENCH_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define POLKIT_BENCH_UNDER_ASAN 1
#endif
#endif

namespace {

#if !defined(POLKIT_BENCH_UNDER_ASAN)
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

#if !defined(POLKIT_BENCH_UNDER_ASAN)
#if defined(__GNUC__) && !defined(__clang__)
#define POLKIT_BENCH_NOINLINE __attribute__((noinline))
#else
#define POLKIT_BENCH_NOINLINE
#endif

POLKIT_BENCH_NOINLINE void* operator new(std::size_t size)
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

POLKIT_BENCH_NOINLINE void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

POLKIT_BENCH_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    return std::malloc(size == 0 ? 1 : size);
}

POLKIT_BENCH_NOINLINE void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return ::operator new(size, std::nothrow);
}

POLKIT_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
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

POLKIT_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return ::operator new(size, alignment);
}

POLKIT_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

POLKIT_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return ::operator new(size, alignment, std::nothrow);
}

POLKIT_BENCH_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

POLKIT_BENCH_NOINLINE void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

POLKIT_BENCH_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

POLKIT_BENCH_NOINLINE void operator delete[](void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

POLKIT_BENCH_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

POLKIT_BENCH_NOINLINE void operator delete[](void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

POLKIT_BENCH_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}

POLKIT_BENCH_NOINLINE void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

namespace PhosphorServicePolkit {

class BenchPolkitSession : public detail::AuthenticationSession
{
public:
    explicit BenchPolkitSession(QObject* parent)
        : AuthenticationSession(parent)
    {
    }
    void initiate() override
    {
    }
    void respond(const QString&) override
    {
    }
    void cancel() override
    {
    }
    void ask(const QString& prompt)
    {
        Q_EMIT requested(prompt, false);
    }
    void finish(bool gained)
    {
        Q_EMIT completed(gained);
    }
};

class PolkitAgentTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void agentGetterScanBurst()
    {
        PolkitAgent agent(QStringLiteral("bench-session"), QStringLiteral("/bench/agent"));
        quint64 acc = 0;
        QBENCHMARK {
            for (int i = 0; i < 10000; ++i) {
                acc += static_cast<quint64>(agent.phase());
                acc += agent.registered() ? 1u : 0u;
                acc += agent.inputReady() ? 1u : 0u;
                acc += agent.busy() ? 1u : 0u;
                acc += agent.canRetry() ? 1u : 0u;
            }
        }
        QCOMPARE(acc, uint64_t(0));
    }

    void agentGetterScanAllocs()
    {
#if defined(POLKIT_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        AllocScope baseline;
        PolkitAgent probe(QStringLiteral("bench-session"), QStringLiteral("/bench/agent"));
        baseline.finish();
        QVERIFY(!probe.registered());
        QVERIFY2(baseline.count > 0, "Cross-DSO allocation counter did not observe library heap allocations");

        PolkitAgent agent(QStringLiteral("bench-session"), QStringLiteral("/bench/agent"));
        quint64 acc = 0;
        AllocScope scope;
        for (int i = 0; i < 10000; ++i) {
            acc += static_cast<quint64>(agent.phase());
            acc += agent.registered() ? 1u : 0u;
            acc += agent.inputReady() ? 1u : 0u;
            acc += agent.busy() ? 1u : 0u;
            acc += agent.canRetry() ? 1u : 0u;
        }
        scope.finish();
        QCOMPARE(acc, uint64_t(0));
        qInfo("BENCH agentGetterScan (10000 scans): allocs=%llu bytes=%llu",
              static_cast<unsigned long long>(scope.count), static_cast<unsigned long long>(scope.bytes));
        QCOMPARE(scope.count, uint64_t(0));
#endif
    }

    void storeGetterScanBurst()
    {
        std::array<PolkitStore, 4> stores = {
            PolkitStore(QStringLiteral("s0"), QStringLiteral("/a0")),
            PolkitStore(QStringLiteral("s1"), QStringLiteral("/a1")),
            PolkitStore(QStringLiteral("s2"), QStringLiteral("/a2")),
            PolkitStore(QStringLiteral("s3"), QStringLiteral("/a3")),
        };
        const PolkitRequestData req{
            .actionId = QStringLiteral("org.example.bench"),
            .message = QStringLiteral("Authenticate"),
            .iconName = QStringLiteral("dialog-password"),
            .details = {},
            .cookie = QStringLiteral("cookie"),
            .identities = {QStringLiteral("unix-user:alice")},
        };
        // Slot 0: Idle (0)
        // Slot 1: Registered + Starting (phase=1, registered=1, busy=1 -> 3)
        (void)stores[1].setRegistered(true);
        (void)stores[1].beginRequest(req);
        (void)stores[1].beginAuthenticate(true);
        // Slot 2: Prompt + active session (phase=2, inputReady=1 -> 3)
        (void)stores[2].beginRequest(req);
        const auto s2Auth = stores[2].beginAuthenticate(true);
        QVERIFY(stores[2].attachSession(s2Auth.sessionGeneration));
        QVERIFY(stores[2].onPromptRequested(s2Auth.sessionGeneration, QStringLiteral("Password:"), false).accepted);
        // Slot 3: Unavailable + canRetry (phase=4, canRetry=1 -> 5)
        (void)stores[3].beginRequest(req);
        const auto s3Auth = stores[3].beginAuthenticate(true);
        QVERIFY(stores[3].onSessionCompleted(s3Auth.sessionGeneration, false).accepted);

        const PolkitStore* volatile storesPtr = stores.data();
        quint64 expectedPerIter = 2500u * (0u + 3u + 3u + 5u);
        quint64 lastAcc = 0;
        QBENCHMARK {
            quint64 acc = 0;
            const PolkitStore* base = storesPtr;
            for (int i = 0; i < 10000; ++i) {
                const PolkitStore& store = base[i & 3];
                acc += static_cast<quint64>(store.phase());
                acc += store.registered() ? 1u : 0u;
                acc += store.inputReady() ? 1u : 0u;
                acc += store.busy() ? 1u : 0u;
                acc += store.canRetry() ? 1u : 0u;
            }
            lastAcc = acc;
        }
        QCOMPARE(lastAcc, expectedPerIter);
    }

    void storeConversationCycleBurst()
    {
        PolkitStore store(QStringLiteral("bench-session"), QStringLiteral("/bench/agent"));
        const PolkitRequestData templateReq{
            .actionId = QStringLiteral("org.example.bench"),
            .message = QStringLiteral("Authenticate for benchmark"),
            .iconName = QStringLiteral("dialog-password"),
            .details = {},
            .cookie = QStringLiteral("bench-cookie"),
            .identities = {QStringLiteral("unix-user:alice")},
        };
        const QString prompt = QStringLiteral("Password:");

        uint64_t completedCount = 0;
        QBENCHMARK {
            for (int i = 0; i < 100; ++i) {
                const auto reqTx = store.beginRequest(templateReq);
                const auto authTx = store.beginAuthenticate(true);
                const bool attached = store.attachSession(authTx.sessionGeneration);
                const auto promptTx = store.onPromptRequested(authTx.sessionGeneration, prompt, false);
                const auto respTx = store.onRespond();
                const auto compTx = store.onSessionCompleted(authTx.sessionGeneration, true);
                if (reqTx.accepted && authTx.accepted && attached && promptTx.accepted && respTx.accepted
                    && compTx.gainedAuthorization) {
                    ++completedCount;
                }
            }
        }
        QVERIFY(completedCount >= 100 && (completedCount % 100) == 0);
    }

    void storeConversationCycleAllocs()
    {
#if defined(POLKIT_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        AllocScope baseline;
        PolkitAgent probe(QStringLiteral("bench-session"), QStringLiteral("/bench/agent"));
        baseline.finish();
        QVERIFY(!probe.registered());
        QVERIFY2(baseline.count > 0, "Cross-DSO allocation counter did not observe library heap allocations");

        PolkitStore store(QStringLiteral("bench-session"), QStringLiteral("/bench/agent"));
        const PolkitRequestData templateReq{
            .actionId = QStringLiteral("org.example.bench"),
            .message = QStringLiteral("Authenticate for benchmark"),
            .iconName = QStringLiteral("dialog-password"),
            .details = {},
            .cookie = QStringLiteral("bench-cookie"),
            .identities = {QStringLiteral("unix-user:alice")},
        };
        const QString prompt = QStringLiteral("Password:");

        // Warm up once before counting steady-state allocations.
        {
            (void)store.beginRequest(templateReq);
            const auto authTx = store.beginAuthenticate(true);
            QVERIFY(store.attachSession(authTx.sessionGeneration));
            QVERIFY(store.onPromptRequested(authTx.sessionGeneration, prompt, false).accepted);
            QVERIFY(store.onRespond().accepted);
            QVERIFY(store.onSessionCompleted(authTx.sessionGeneration, true).gainedAuthorization);
        }

        uint64_t completedCount = 0;
        AllocScope scope;
        for (int i = 0; i < 100; ++i) {
            const auto reqTx = store.beginRequest(templateReq);
            const auto authTx = store.beginAuthenticate(true);
            const bool attached = store.attachSession(authTx.sessionGeneration);
            const auto promptTx = store.onPromptRequested(authTx.sessionGeneration, prompt, false);
            const auto respTx = store.onRespond();
            const auto compTx = store.onSessionCompleted(authTx.sessionGeneration, true);
            if (reqTx.accepted && authTx.accepted && attached && promptTx.accepted && respTx.accepted
                && compTx.gainedAuthorization) {
                ++completedCount;
            }
        }
        scope.finish();
        QCOMPARE(completedCount, uint64_t(100));
        qInfo("BENCH storeConversationCycle (100 cycles): allocs=%llu bytes=%llu",
              static_cast<unsigned long long>(scope.count), static_cast<unsigned long long>(scope.bytes));
        QCOMPARE(scope.count, uint64_t(0));
#endif
    }

    void agentConversationCycleBurst()
    {
        PolkitAgent agent(QStringLiteral("bench-session"), QStringLiteral("/bench/agent"));
        const QString actionId = QStringLiteral("org.example.bench");
        const QString message = QStringLiteral("Authenticate for benchmark");
        const QString iconName = QStringLiteral("dialog-password");
        const QVariantMap details;
        const QString cookie = QStringLiteral("bench-cookie");
        const QStringList identities = {QStringLiteral("unix-user:alice")};
        const QString prompt = QStringLiteral("Password:");
        const QString answer = QStringLiteral("secret");

        quint64 completedCount = 0;
        QBENCHMARK {
            for (int i = 0; i < 100; ++i) {
                BenchPolkitSession* lastSession = nullptr;
                agent.beginRequest(
                    actionId, message, iconName, details, cookie, identities,
                    [&lastSession](int, QObject* parent) -> detail::AuthenticationSession* {
                        lastSession = new BenchPolkitSession(parent);
                        return lastSession;
                    },
                    [&completedCount]() {
                        ++completedCount;
                    });
                agent.authenticate();
                lastSession->ask(prompt);
                agent.respond(answer);
                lastSession->finish(true);
            }
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        }
        QVERIFY(completedCount >= 100 && (completedCount % 100) == 0);
    }
};

} // namespace PhosphorServicePolkit

QTEST_GUILESS_MAIN(PhosphorServicePolkit::PolkitAgentTest)
#include "test_polkit_benchmark.moc"
