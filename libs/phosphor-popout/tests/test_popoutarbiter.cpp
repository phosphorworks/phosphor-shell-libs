// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Unit tests for the QObject-free data-oriented PopoutArbiter.
// Covers generational handles, dense swap-and-pop, exclusivity planning,
// empty-id queries, overwrite counters, and zero steady-state allocations.

#include <PhosphorPopout/PopoutArbiter.h>

#include <QTest>

#include <array>
#include <cstddef>
#include <cstdlib>
#include <memory_resource>
#include <new>
#include <vector>

using namespace PhosphorPopout;

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_POPOUT_ARBITER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_POPOUT_ARBITER_ASAN 1
#else
#define PHOSPHOR_POPOUT_ARBITER_ASAN 0
#endif
#else
#define PHOSPHOR_POPOUT_ARBITER_ASAN 0
#endif

namespace {

#if !PHOSPHOR_POPOUT_ARBITER_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
#endif

struct AllocCounter
{
    AllocCounter()
    {
#if !PHOSPHOR_POPOUT_ARBITER_ASAN
        t_allocCount = 0;
        t_countAllocs = true;
#endif
    }
    ~AllocCounter()
    {
#if !PHOSPHOR_POPOUT_ARBITER_ASAN
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const
    {
#if !PHOSPHOR_POPOUT_ARBITER_ASAN
        return t_allocCount;
#else
        return 0;
#endif
    }
};

} // namespace

#if !PHOSPHOR_POPOUT_ARBITER_ASAN
void* operator new(std::size_t size)
{
    if (t_countAllocs)
        ++t_allocCount;
    if (size == 0)
        size = 1;
    void* ptr = std::malloc(size);
    if (!ptr)
        std::abort();
    return ptr;
}

void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (t_countAllocs)
        ++t_allocCount;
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

class PopoutArbiterTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void generationalHandlesRejectStaleLookups();
    void swapAndPopPreservesRemainingEntries();
    void evaluateOpenCoversExclusivityModes();
    void collectFiltersMixedModesAndVectorOverloads();
    void anonymousEmptyIdMatchesQueriesButAllowsMultiple();
    void overwriteExistingTransportHandleUpdatesCounters();
    void steadyStateZeroHeapAllocations();
};

void PopoutArbiterTest::generationalHandlesRejectStaleLookups()
{
    PopoutArbiter arbiter;
    const InsertResult first =
        arbiter.insert(QStringLiteral("t1"), QStringLiteral("cal"), QStringLiteral("s1"), ExclusiveMode::Cooperative);
    QVERIFY(first.handle.isValid());
    QVERIFY(arbiter.isAlive(first.handle));
    QCOMPARE(arbiter.mode(first.handle), std::optional<ExclusiveMode>(ExclusiveMode::Cooperative));

    const RemoveResult removed = arbiter.remove(first.handle);
    QVERIFY(removed.removed);
    QCOMPARE(removed.popoutId, QStringLiteral("cal"));
    QCOMPARE(removed.transportHandle, QStringLiteral("t1"));
    QVERIFY(!arbiter.isAlive(first.handle));
    QCOMPARE(arbiter.mode(first.handle), std::nullopt);
    QCOMPARE(arbiter.cold(first.handle), nullptr);
    QVERIFY(!arbiter.remove(first.handle).removed);

    // Reusing the freed slot bumps the generation so stale handles stay invalid.
    const InsertResult second =
        arbiter.insert(QStringLiteral("t2"), QStringLiteral("menu"), QStringLiteral("s1"), ExclusiveMode::Detached);
    QCOMPARE(second.handle.index, first.handle.index);
    QVERIFY(second.handle.generation != first.handle.generation);
    QVERIFY(!arbiter.isAlive(first.handle));
    QVERIFY(!arbiter.remove(first.handle).removed);
    QCOMPARE(arbiter.mode(first.handle), std::nullopt);
    QVERIFY(arbiter.isAlive(second.handle));
    QCOMPARE(arbiter.mode(second.handle), std::optional<ExclusiveMode>(ExclusiveMode::Detached));
    const PopoutCold* secondCold = arbiter.cold(second.handle);
    QVERIFY(secondCold != nullptr);
    QCOMPARE(secondCold->popoutId, QStringLiteral("menu"));
}

void PopoutArbiterTest::swapAndPopPreservesRemainingEntries()
{
    PopoutArbiter arbiter;
    std::vector<PopoutHandle> handles;
    for (int i = 0; i < 8; ++i) {
        const ExclusiveMode m = (i % 3 == 0) ? ExclusiveMode::Modal
            : (i % 3 == 1)                   ? ExclusiveMode::Cooperative
                                             : ExclusiveMode::Detached;
        const InsertResult r = arbiter.insert(QStringLiteral("th-%1").arg(i), QStringLiteral("id-%1").arg(i),
                                              QStringLiteral("sc-%1").arg(i), m);
        handles.push_back(r.handle);
    }

    QVERIFY(arbiter.remove(handles[0]).removed);
    QVERIFY(arbiter.remove(handles[3]).removed);
    QVERIFY(arbiter.remove(handles[5]).removed);
    QVERIFY(arbiter.remove(handles[7]).removed);

    QCOMPARE(arbiter.count(), 4u);
    for (size_t i = 0; i < handles.size(); ++i) {
        const bool closed = (i == 0 || i == 3 || i == 5 || i == 7);
        QCOMPARE(arbiter.isAlive(handles[i]), !closed);
        if (!closed) {
            const PopoutCold* c = arbiter.cold(handles[i]);
            QVERIFY(c != nullptr);
            QCOMPARE(c->popoutId, QStringLiteral("id-%1").arg(i));
            QCOMPARE(arbiter.findByPopoutId(c->popoutId), handles[i]);
            QCOMPARE(arbiter.findByTransportHandle(c->transportHandle), handles[i]);
        }
    }
}

void PopoutArbiterTest::evaluateOpenCoversExclusivityModes()
{
    PopoutArbiter arbiter;
    const InsertResult coop = arbiter.insert(QStringLiteral("t1"), QStringLiteral("cal"), QStringLiteral("default"),
                                             ExclusiveMode::Cooperative);

    // Duplicate id rejected across all modes.
    const OpenPlan dup = arbiter.evaluateOpen(QStringLiteral("cal"), QStringLiteral("other"), ExclusiveMode::Detached);
    QCOMPARE(dup.decision, OpenDecision::RejectDuplicateId);

    // Same-scope cooperative reports scopeVictim.
    const OpenPlan swap =
        arbiter.evaluateOpen(QStringLiteral("launcher"), QStringLiteral("default"), ExclusiveMode::Cooperative);
    QCOMPARE(swap.decision, OpenDecision::Allow);
    QCOMPARE(swap.scopeVictim, coop.handle);
    QVERIFY(!swap.sweepAllCooperatives);

    // Modal requests cooperative sweep when any cooperative is open.
    const OpenPlan modalPlan =
        arbiter.evaluateOpen(QStringLiteral("confirm"), QStringLiteral("default"), ExclusiveMode::Modal);
    QCOMPARE(modalPlan.decision, OpenDecision::Allow);
    QVERIFY(modalPlan.sweepAllCooperatives);

    // While a modal is open, new cooperatives are rejected while detached and modal stack.
    const InsertResult modal = arbiter.insert(QStringLiteral("t2"), QStringLiteral("confirm"),
                                              QStringLiteral("default"), ExclusiveMode::Modal);
    QVERIFY(modal.modalActivated);
    QCOMPARE(arbiter.evaluateOpen(QStringLiteral("other"), QStringLiteral("s2"), ExclusiveMode::Cooperative).decision,
             OpenDecision::RejectModalActive);
    QCOMPARE(arbiter.evaluateOpen(QStringLiteral("pin"), QStringLiteral("s2"), ExclusiveMode::Detached).decision,
             OpenDecision::Allow);
    QCOMPARE(arbiter.evaluateOpen(QStringLiteral("confirm2"), QStringLiteral("s2"), ExclusiveMode::Modal).decision,
             OpenDecision::Allow);
}

void PopoutArbiterTest::collectFiltersMixedModesAndVectorOverloads()
{
    PopoutArbiter arbiter;
    const InsertResult c1 =
        arbiter.insert(QStringLiteral("t1"), QStringLiteral("c1"), QStringLiteral("s1"), ExclusiveMode::Cooperative);
    const InsertResult d1 =
        arbiter.insert(QStringLiteral("t2"), QStringLiteral("d1"), QStringLiteral("s1"), ExclusiveMode::Detached);
    const InsertResult m1 =
        arbiter.insert(QStringLiteral("t3"), QStringLiteral("m1"), QStringLiteral("s1"), ExclusiveMode::Modal);
    const InsertResult c2 =
        arbiter.insert(QStringLiteral("t4"), QStringLiteral("c2"), QStringLiteral("s2"), ExclusiveMode::Cooperative);

    std::vector<PopoutHandle> coops;
    arbiter.collectCooperatives(coops);
    QCOMPARE(coops.size(), size_t{2});
    QCOMPARE(coops[0], c1.handle);
    QCOMPARE(coops[1], c2.handle);

    std::vector<PopoutHandle> all;
    arbiter.collectAll(all);
    QCOMPARE(all.size(), size_t{4});
    QCOMPARE(all[0], c1.handle);
    QCOMPARE(all[1], d1.handle);
    QCOMPARE(all[2], m1.handle);
    QCOMPARE(all[3], c2.handle);
}

void PopoutArbiterTest::anonymousEmptyIdMatchesQueriesButAllowsMultiple()
{
    PopoutArbiter arbiter;
    QVERIFY(!arbiter.isOpen(QString()));
    QVERIFY(arbiter.transportHandleForId(QString()).isEmpty());

    const InsertResult first =
        arbiter.insert(QStringLiteral("t1"), QString(), QStringLiteral("s1"), ExclusiveMode::Cooperative);
    QVERIFY(first.handle.isValid());
    QVERIFY(arbiter.isOpen(QString()));
    QCOMPARE(arbiter.transportHandleForId(QString()), QStringLiteral("t1"));

    // Empty popoutId does not trigger duplicate-id rejection.
    const OpenPlan secondPlan = arbiter.evaluateOpen(QString(), QStringLiteral("s2"), ExclusiveMode::Cooperative);
    QCOMPARE(secondPlan.decision, OpenDecision::Allow);
}

void PopoutArbiterTest::overwriteExistingTransportHandleUpdatesCounters()
{
    PopoutArbiter arbiter;
    const InsertResult r1 =
        arbiter.insert(QStringLiteral("t1"), QStringLiteral("a"), QStringLiteral("s1"), ExclusiveMode::Cooperative);
    QCOMPARE(arbiter.cooperativeCount(), 1u);
    QCOMPARE(arbiter.modalCount(), 0u);

    const InsertResult r2 =
        arbiter.insert(QStringLiteral("t1"), QStringLiteral("a"), QStringLiteral("s1"), ExclusiveMode::Modal);
    QCOMPARE(r2.handle, r1.handle);
    QVERIFY(r2.modalActivated);
    QVERIFY(!r2.modalDeactivated);
    QCOMPARE(arbiter.count(), 1u);
    QCOMPARE(arbiter.cooperativeCount(), 0u);
    QCOMPARE(arbiter.modalCount(), 1u);

    // Overwriting the sole Modal with Detached must report modalDeactivated.
    const InsertResult r3 =
        arbiter.insert(QStringLiteral("t1"), QStringLiteral("a"), QStringLiteral("s1"), ExclusiveMode::Detached);
    QCOMPARE(r3.handle, r1.handle);
    QVERIFY(!r3.modalActivated);
    QVERIFY(r3.modalDeactivated);
    QCOMPARE(arbiter.modalCount(), 0u);
    QVERIFY(!arbiter.isModalActive());

    const RemoveResult rem = arbiter.remove(r3.handle);
    QVERIFY(rem.removed);
    QVERIFY(!rem.modalDeactivated);
    QCOMPARE(arbiter.count(), 0u);
}

void PopoutArbiterTest::steadyStateZeroHeapAllocations()
{
    constexpr uint32_t kCount = 64;
    PopoutArbiter arbiter;

    // Positive baseline verifying operator new interposition observes allocations
    // inside libPhosphorPopout.so.
    {
        AllocCounter reserveAllocs;
        arbiter.reserve(kCount);
#if !PHOSPHOR_POPOUT_ARBITER_ASAN
        QVERIFY(reserveAllocs.count() > std::size_t{0});
#endif
    }

    std::vector<QString> transportHandles;
    std::vector<QString> ids;
    std::vector<QString> scopes;
    transportHandles.reserve(kCount);
    ids.reserve(kCount);
    scopes.reserve(kCount);
    for (uint32_t i = 0; i < kCount; ++i) {
        transportHandles.push_back(QStringLiteral("th-%1").arg(i));
        ids.push_back(QStringLiteral("id-%1").arg(i));
        scopes.push_back(QStringLiteral("sc-%1").arg(i));
    }

    std::vector<PopoutHandle> handles;
    handles.reserve(kCount);
    alignas(PopoutHandle) std::array<std::byte, 2048> stackBuf;

    // Warm up slots and tables.
    for (uint32_t i = 0; i < kCount; ++i)
        handles.push_back(arbiter.insert(transportHandles[i], ids[i], scopes[i], ExclusiveMode::Cooperative).handle);
    for (PopoutHandle h : handles)
        QVERIFY(arbiter.remove(h).removed);
    handles.clear();

    // Steady-state cycle: evaluateOpen, insert, lookup, collectCooperatives,
    // collectAll, and remove must perform zero heap allocations.
    AllocCounter allocs;
    for (uint32_t i = 0; i < kCount; ++i) {
        const OpenPlan plan = arbiter.evaluateOpen(ids[i], scopes[i], ExclusiveMode::Cooperative);
        QCOMPARE(plan.decision, OpenDecision::Allow);
        handles.push_back(arbiter.insert(transportHandles[i], ids[i], scopes[i], ExclusiveMode::Cooperative).handle);
    }
    for (uint32_t i = 0; i < kCount; ++i) {
        QCOMPARE(arbiter.findByPopoutId(ids[i]), handles[i]);
        QCOMPARE(arbiter.findByTransportHandle(transportHandles[i]), handles[i]);
        QCOMPARE(arbiter.findCooperativeInScope(scopes[i]), handles[i]);
    }

    // Unreserved pmr vectors must fit in the stack buffer with zero heap fallback.
    std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
    std::pmr::vector<PopoutHandle> all(&arena);
    arbiter.collectAll(all);
    QCOMPARE(all.size(), size_t{kCount});

    std::pmr::vector<PopoutHandle> victims(&arena);
    arbiter.collectCooperatives(victims);
    QCOMPARE(victims.size(), size_t{kCount});

    for (PopoutHandle h : victims)
        QVERIFY(arbiter.remove(h).removed);
    QVERIFY(arbiter.isEmpty());

#if !PHOSPHOR_POPOUT_ARBITER_ASAN
    QCOMPARE(allocs.count(), std::size_t{0});
#endif
}

QTEST_GUILESS_MAIN(PopoutArbiterTest)
#include "test_popoutarbiter.moc"
