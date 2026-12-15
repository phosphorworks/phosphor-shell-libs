// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Benchmark for phosphor-popout. Measures CPU time and heap allocation counts
// on representative PopoutController workloads using an allocation-free fake
// transport so measurements isolate the popout arbiter and controller.

#include <PhosphorPopout/IPopoutTransport.h>
#include <PhosphorPopout/PopoutController.h>
#include <PhosphorPopout/PopoutRequest.h>

#include <QTest>

#include <chrono>
#include <cstdlib>
#include <new>
#include <vector>

using namespace PhosphorPopout;

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_POPOUT_BENCH_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_POPOUT_BENCH_ASAN 1
#else
#define PHOSPHOR_POPOUT_BENCH_ASAN 0
#endif
#else
#define PHOSPHOR_POPOUT_BENCH_ASAN 0
#endif

namespace {

#if !PHOSPHOR_POPOUT_BENCH_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
thread_local std::size_t t_allocBytes = 0;
#endif

struct AllocScope
{
    AllocScope()
    {
#if !PHOSPHOR_POPOUT_BENCH_ASAN
        t_allocCount = 0;
        t_allocBytes = 0;
        t_countAllocs = true;
#endif
    }
    ~AllocScope()
    {
#if !PHOSPHOR_POPOUT_BENCH_ASAN
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const
    {
#if !PHOSPHOR_POPOUT_BENCH_ASAN
        return t_allocCount;
#else
        return 0;
#endif
    }
    [[nodiscard]] std::size_t bytes() const
    {
#if !PHOSPHOR_POPOUT_BENCH_ASAN
        return t_allocBytes;
#else
        return 0;
#endif
    }
};

void logBench(const char* name, int items, long long us, const AllocScope& allocs)
{
#if !PHOSPHOR_POPOUT_BENCH_ASAN
    qInfo("[bench] %s (%d items): %lld us, %zu allocs, %zu bytes", name, items, us, allocs.count(), allocs.bytes());
#else
    Q_UNUSED(allocs)
    qInfo("[bench] %s (%d items): %lld us, allocs n/a (ASan)", name, items, us);
#endif
}

// Allocation-free fake transport backed by a pre-populated ring of handle strings.
class BenchTransport final : public IPopoutTransport
{
public:
    explicit BenchTransport(std::size_t poolSize)
    {
        m_handles.reserve(poolSize);
        for (std::size_t i = 0; i < poolSize; ++i)
            m_handles.push_back(QStringLiteral("bh-%1").arg(i));
    }

    QString openSurface(const PopoutRequest&) override
    {
        const QString& h = m_handles[m_next];
        m_next = (m_next + 1) % m_handles.size();
        ++openCalls;
        return h;
    }

    void closeSurface(const QString&) override
    {
        ++closeCalls;
    }

    void setSurfaceDismissedCallback(std::function<void(const QString&)> cb) override
    {
        dismissedCb = std::move(cb);
    }

    void resetRing() noexcept
    {
        m_next = 0;
    }

    std::size_t openCalls = 0;
    std::size_t closeCalls = 0;
    std::function<void(const QString&)> dismissedCb;

private:
    std::vector<QString> m_handles;
    std::size_t m_next = 0;
};

constexpr int kPopoutCount = 64;

} // namespace

#if !PHOSPHOR_POPOUT_BENCH_ASAN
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

class PopoutBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void benchmarkOpenCloseChurn();
    void benchmarkCooperativeSwap();
    void benchmarkModalSuppressAndCloseAll();
    void benchmarkLookupHotPath();
};

void PopoutBenchmark::benchmarkOpenCloseChurn()
{
    BenchTransport transport(kPopoutCount * 2);
    PopoutController controller(&transport);

    std::vector<PopoutRequest> requests;
    requests.reserve(kPopoutCount);
    for (int i = 0; i < kPopoutCount; ++i) {
        PopoutRequest req;
        req.popoutId = QStringLiteral("popout-%1").arg(i);
        req.scope = QStringLiteral("scope-%1").arg(i);
        req.exclusive = (i % 4 == 0) ? ExclusiveMode::Detached : ExclusiveMode::Cooperative;
        requests.push_back(req);
    }

    std::vector<QString> handles;
    handles.reserve(kPopoutCount);

    // Warm up tables.
    for (const auto& req : requests)
        handles.push_back(controller.open(req));
    QCOMPARE(controller.arbiter().count(), static_cast<uint32_t>(kPopoutCount));
    for (const auto& h : handles)
        controller.close(h);
    QVERIFY(controller.arbiter().isEmpty());
    handles.clear();
    transport.resetRing();

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        for (const auto& req : requests)
            handles.push_back(controller.open(req));
        for (const auto& h : handles)
            controller.close(h);
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("openCloseChurn", kPopoutCount, static_cast<long long>(us), allocs);
        handles.clear();
        transport.resetRing();
    }

    QBENCHMARK {
        for (const auto& req : requests)
            handles.push_back(controller.open(req));
        for (const auto& h : handles)
            controller.close(h);
        handles.clear();
        transport.resetRing();
    }
    QVERIFY(!controller.isOpen(requests.front().popoutId));
}

void PopoutBenchmark::benchmarkCooperativeSwap()
{
    BenchTransport transport(kPopoutCount * 2);
    PopoutController controller(&transport);

    constexpr int kScopes = 8;
    std::vector<PopoutRequest> waveA;
    std::vector<PopoutRequest> waveB;
    waveA.reserve(kScopes);
    waveB.reserve(kScopes);
    for (int i = 0; i < kScopes; ++i) {
        PopoutRequest a;
        a.popoutId = QStringLiteral("coop-a-%1").arg(i);
        a.scope = QStringLiteral("output-%1").arg(i);
        a.exclusive = ExclusiveMode::Cooperative;
        waveA.push_back(a);

        PopoutRequest b;
        b.popoutId = QStringLiteral("coop-b-%1").arg(i);
        b.scope = a.scope;
        b.exclusive = ExclusiveMode::Cooperative;
        waveB.push_back(b);
    }

    // Seed waveA and warm up.
    for (const auto& req : waveA)
        QVERIFY(!controller.open(req).isEmpty());
    for (const auto& req : waveB)
        QVERIFY(!controller.open(req).isEmpty());
    for (const auto& req : waveA)
        QVERIFY(!controller.open(req).isEmpty());

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        for (int round = 0; round < 4; ++round) {
            for (const auto& req : waveB)
                Q_UNUSED(controller.open(req))
            for (const auto& req : waveA)
                Q_UNUSED(controller.open(req))
        }
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("cooperativeSwap", kScopes * 8, static_cast<long long>(us), allocs);
    }

    QBENCHMARK {
        for (int round = 0; round < 4; ++round) {
            for (const auto& req : waveB)
                Q_UNUSED(controller.open(req))
            for (const auto& req : waveA)
                Q_UNUSED(controller.open(req))
        }
    }
    QVERIFY(controller.isOpen(waveA.front().popoutId));
    QVERIFY(!controller.isOpen(waveB.front().popoutId));
}

void PopoutBenchmark::benchmarkModalSuppressAndCloseAll()
{
    BenchTransport transport(kPopoutCount * 2);
    PopoutController controller(&transport);

    constexpr int kCoopCount = 32;
    constexpr int kDetachedCount = 16;
    std::vector<PopoutRequest> coops;
    coops.reserve(kCoopCount);
    for (int i = 0; i < kCoopCount; ++i) {
        PopoutRequest req;
        req.popoutId = QStringLiteral("c-%1").arg(i);
        req.scope = QStringLiteral("s-%1").arg(i);
        req.exclusive = ExclusiveMode::Cooperative;
        coops.push_back(req);
    }
    std::vector<PopoutRequest> detached;
    detached.reserve(kDetachedCount);
    for (int i = 0; i < kDetachedCount; ++i) {
        PopoutRequest req;
        req.popoutId = QStringLiteral("d-%1").arg(i);
        req.exclusive = ExclusiveMode::Detached;
        detached.push_back(req);
    }
    PopoutRequest modal;
    modal.popoutId = QStringLiteral("modal-confirm");
    modal.exclusive = ExclusiveMode::Modal;

    auto runCycle = [&]() {
        for (const auto& req : coops)
            Q_UNUSED(controller.open(req))
        for (const auto& req : detached)
            Q_UNUSED(controller.open(req))
        Q_UNUSED(controller.open(modal))
        controller.closeAll();
        transport.resetRing();
    };

    // Warm up and verify the cycle actually opens and sweeps popouts.
    for (const auto& req : coops)
        QVERIFY(!controller.open(req).isEmpty());
    for (const auto& req : detached)
        QVERIFY(!controller.open(req).isEmpty());
    QCOMPARE(controller.arbiter().count(), static_cast<uint32_t>(kCoopCount + kDetachedCount));
    QVERIFY(!controller.open(modal).isEmpty());
    QVERIFY(controller.isModalActive());
    QCOMPARE(controller.arbiter().count(), static_cast<uint32_t>(kDetachedCount + 1));
    controller.closeAll();
    QVERIFY(controller.arbiter().isEmpty());
    transport.resetRing();

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        runCycle();
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("modalSuppressAndCloseAll", kCoopCount + kDetachedCount + 1, static_cast<long long>(us), allocs);
    }

    QBENCHMARK {
        runCycle();
    }
    QVERIFY(!controller.isModalActive());
    QVERIFY(!controller.isOpen(modal.popoutId));
}

void PopoutBenchmark::benchmarkLookupHotPath()
{
    BenchTransport transport(kPopoutCount * 2);
    PopoutController controller(&transport);

    std::vector<QString> presentIds;
    presentIds.reserve(kPopoutCount);
    for (int i = 0; i < kPopoutCount; ++i) {
        PopoutRequest req;
        req.popoutId = QStringLiteral("id-%1").arg(i);
        req.scope = QStringLiteral("sc-%1").arg(i);
        req.exclusive = ExclusiveMode::Cooperative;
        presentIds.push_back(req.popoutId);
        QVERIFY(!controller.open(req).isEmpty());
    }
    std::vector<QString> absentIds;
    absentIds.reserve(16);
    for (int i = 0; i < 16; ++i)
        absentIds.push_back(QStringLiteral("missing-%1").arg(i));

    std::size_t hits = 0;
    auto probeAll = [&]() {
        for (const auto& id : presentIds) {
            if (controller.isOpen(id))
                ++hits;
            if (!controller.handleFor(id).isEmpty())
                ++hits;
        }
        for (const auto& id : absentIds) {
            if (controller.isOpen(id))
                ++hits;
        }
    };

    probeAll(); // warm up

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        probeAll();
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("lookupHotPath", kPopoutCount * 2 + 16, static_cast<long long>(us), allocs);
    }

    QBENCHMARK {
        probeAll();
    }
    QVERIFY(hits > 0);
}

QTEST_GUILESS_MAIN(PopoutBenchmark)
#include "test_popout_benchmark.moc"
