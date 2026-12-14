// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Unit tests for the data-oriented NotificationStore: generational slot map
// safety, dense swap-and-pop integrity, deterministic expiry collection,
// pause/resume/replace invariants, two-phase close readability, and zero
// steady-state heap allocations after capacity warm-up.

#include <PhosphorServiceNotifications/NotificationStore.h>

#include <QTest>

#include <array>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <memory_resource>
#include <new>
#include <vector>

using namespace PhosphorServiceNotifications;

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_NOTIF_STORE_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_NOTIF_STORE_ASAN 1
#else
#define PHOSPHOR_NOTIF_STORE_ASAN 0
#endif
#else
#define PHOSPHOR_NOTIF_STORE_ASAN 0
#endif

namespace {

#if !PHOSPHOR_NOTIF_STORE_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
#endif

struct AllocCounter
{
    AllocCounter()
    {
#if !PHOSPHOR_NOTIF_STORE_ASAN
        t_allocCount = 0;
        t_countAllocs = true;
#endif
    }
    ~AllocCounter()
    {
#if !PHOSPHOR_NOTIF_STORE_ASAN
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const
    {
#if !PHOSPHOR_NOTIF_STORE_ASAN
        return t_allocCount;
#else
        return 0;
#endif
    }
};

} // namespace

#if !PHOSPHOR_NOTIF_STORE_ASAN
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

class NotificationStoreTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void generationalHandlesRejectStaleLookups();
    void swapAndPopPreservesRemainingEntries();
    void deterministicBatchExpiryAndEarliestDeadline();
    void collectExpiredAtSentinelNeverMatchesNonExpiring();
    void pauseResumeAndReplacePreservesState();
    void twoPhaseCloseKeepsDataReadableUntilFinalize();
    void senderAuthorizationOnReplace();
    void steadyStateZeroHeapAllocations();
};

void NotificationStoreTest::generationalHandlesRejectStaleLookups()
{
    NotificationStore store;
    NotificationInput input;
    input.appName = QStringLiteral("Mail");
    input.summary = QStringLiteral("First");
    input.expireTimeout = 0;

    const IngestResult first = store.ingest(input, 100, 1000);
    QVERIFY(first.handle.isValid());
    QVERIFY(store.isAlive(first.handle));
    QCOMPARE(store.id(first.handle), first.id);

    QVERIFY(store.close(first.handle));
    QVERIFY(!store.isAlive(first.handle));
    QVERIFY(!store.isReadable(first.handle));
    QCOMPARE(store.cold(first.handle), nullptr);

    // Reusing the freed slot must bump the generation so the stale handle stays invalid.
    input.summary = QStringLiteral("Second");
    const IngestResult second = store.ingest(input, 200, 2000);
    QCOMPARE(second.handle.index, first.handle.index);
    QVERIFY(second.handle.generation != first.handle.generation);
    QVERIFY(!store.isAlive(first.handle));
    QVERIFY(store.isAlive(second.handle));
    const NotificationCold* secondCold = store.cold(second.handle);
    QVERIFY(secondCold != nullptr);
    QCOMPARE(secondCold->summary, QStringLiteral("Second"));
}

void NotificationStoreTest::swapAndPopPreservesRemainingEntries()
{
    NotificationStore store;
    std::vector<IngestResult> items;
    for (int i = 0; i < 10; ++i) {
        NotificationInput input;
        input.appName = QStringLiteral("App%1").arg(i);
        input.summary = QStringLiteral("Sum%1").arg(i);
        input.value = i * 10;
        input.expireTimeout = 1000 + i * 100;
        items.push_back(store.ingest(input, 0, 5000 + i));
    }

    // Close alternating entries from the front and middle to trigger swap-and-pop.
    QVERIFY(store.close(items[0].handle));
    QVERIFY(store.close(items[3].handle));
    QVERIFY(store.close(items[5].handle));
    QVERIFY(store.close(items[9].handle));

    QCOMPARE(store.liveCount(), 6u);
    for (size_t i = 0; i < items.size(); ++i) {
        const bool closed = (i == 0 || i == 3 || i == 5 || i == 9);
        QCOMPARE(store.isAlive(items[i].handle), !closed);
        if (!closed) {
            QCOMPARE(store.id(items[i].handle), items[i].id);
            QCOMPARE(store.value(items[i].handle), static_cast<int32_t>(i * 10));
            QCOMPARE(store.timestampMs(items[i].handle), static_cast<int64_t>(5000 + i));
            const NotificationCold* itemCold = store.cold(items[i].handle);
            QVERIFY(itemCold != nullptr);
            QCOMPARE(itemCold->summary, QStringLiteral("Sum%1").arg(i));
            QCOMPARE(store.findById(items[i].id), items[i].handle);
        }
    }
}

void NotificationStoreTest::deterministicBatchExpiryAndEarliestDeadline()
{
    NotificationStore store;
    NotificationInput a;
    a.summary = QStringLiteral("later");
    a.expireTimeout = 500;
    const IngestResult ra = store.ingest(a, 1000, 10000);

    NotificationInput b;
    b.summary = QStringLiteral("sooner");
    b.expireTimeout = 200;
    const IngestResult rb = store.ingest(b, 1000, 10001);

    NotificationInput c;
    c.summary = QStringLiteral("critical");
    c.urgency = NotificationUrgency::Critical;
    c.expireTimeout = -1;
    const IngestResult rc = store.ingest(c, 1000, 10002);

    QCOMPARE(store.nextDeadlineMs(), 1200);
    QCOMPARE(store.remainingMs(ra.handle), 0);

    alignas(NotificationHandle) std::array<std::byte, 512> stackBuf;
    std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
    std::pmr::vector<NotificationHandle> expired(&arena);

    store.collectExpired(1199, expired);
    QVERIFY(expired.empty());

    store.collectExpired(1200, expired);
    QCOMPARE(expired.size(), size_t{1});
    QCOMPARE(expired[0], rb.handle);
    QVERIFY(store.close(rb.handle));
    QCOMPARE(store.nextDeadlineMs(), 1500);

    store.collectExpired(1600, expired);
    QCOMPARE(expired.size(), size_t{1});
    QCOMPARE(expired[0], ra.handle);
    QVERIFY(store.close(ra.handle));
    QCOMPARE(store.nextDeadlineMs(), NotificationStore::kNoDeadline);
    QVERIFY(store.isAlive(rc.handle));
}

void NotificationStoreTest::collectExpiredAtSentinelNeverMatchesNonExpiring()
{
    NotificationStore store;
    NotificationInput sticky;
    sticky.summary = QStringLiteral("sticky");
    sticky.expireTimeout = 0;
    const IngestResult rSticky = store.ingest(sticky, 1000, 1000);

    NotificationInput paused;
    paused.summary = QStringLiteral("paused");
    paused.expireTimeout = 500;
    const IngestResult rPaused = store.ingest(paused, 1000, 1001);
    QVERIFY(store.setExpiryPaused(rPaused.handle, true, 1050));

    NotificationInput closing;
    closing.summary = QStringLiteral("closing");
    closing.expireTimeout = 500;
    const IngestResult rClosing = store.ingest(closing, 1000, 1002);
    QVERIFY(store.beginClose(rClosing.handle));

    // Also verify saturating arithmetic near INT64_MAX stays below kNoDeadline.
    NotificationInput huge;
    huge.summary = QStringLiteral("huge");
    huge.expireTimeout = 5000;
    const IngestResult rHuge = store.ingest(huge, NotificationStore::kNoDeadline - 10, 1003);
    QCOMPARE(store.deadlineMs(rHuge.handle), NotificationStore::kNoDeadline - 1);

    std::vector<NotificationHandle> expired;
    store.collectExpired(NotificationStore::kNoDeadline, expired);
    QCOMPARE(expired.size(), size_t{1});
    QCOMPARE(expired[0], rHuge.handle);

    QVERIFY(store.close(rHuge.handle));
    store.collectExpired(NotificationStore::kNoDeadline, expired);
    QVERIFY(expired.empty());

    QVERIFY(store.isAlive(rSticky.handle));
    QVERIFY(store.isAlive(rPaused.handle));
    store.finalizeClose(rClosing.handle);
}

void NotificationStoreTest::pauseResumeAndReplacePreservesState()
{
    NotificationStore store;
    NotificationInput input;
    input.summary = QStringLiteral("read");
    input.expireTimeout = 100;

    const IngestResult r = store.ingest(input, 1000, 50000);
    QCOMPARE(store.deadlineMs(r.handle), 1100);
    QCOMPARE(store.remainingMs(r.handle), 0);
    QCOMPARE(store.timestampMs(r.handle), 50000);

    // Pause at t=1040 -> 60ms remaining, no active deadline.
    QVERIFY(store.setExpiryPaused(r.handle, true, 1040));
    QVERIFY(!store.setExpiryPaused(r.handle, true, 1050)); // idempotent
    QVERIFY(store.isPaused(r.handle));
    QCOMPARE(store.deadlineMs(r.handle), NotificationStore::kNoDeadline);
    QCOMPARE(store.remainingMs(r.handle), 60);
    QCOMPARE(store.nextDeadlineMs(), NotificationStore::kNoDeadline);

    // Replace while paused preserves paused state and timestamp, updates remaining to 120ms.
    input.replacesId = r.id;
    input.summary = QStringLiteral("updated");
    input.expireTimeout = 120;
    const IngestResult rep = store.ingest(input, 1500, 60000);
    QVERIFY(rep.replaced);
    QCOMPARE(rep.handle, r.handle);
    QVERIFY(store.isPaused(r.handle));
    QCOMPARE(store.timestampMs(r.handle), 50000);
    QCOMPARE(store.remainingMs(r.handle), 120);
    QCOMPARE(store.deadlineMs(r.handle), NotificationStore::kNoDeadline);

    // Resume at t=2000 -> deadline is 2120.
    QVERIFY(store.setExpiryPaused(r.handle, false, 2000));
    QVERIFY(!store.isPaused(r.handle));
    QCOMPARE(store.deadlineMs(r.handle), 2120);
    QCOMPARE(store.remainingMs(r.handle), 0);
    QCOMPARE(store.nextDeadlineMs(), 2120);
}

void NotificationStoreTest::twoPhaseCloseKeepsDataReadableUntilFinalize()
{
    NotificationStore store;
    NotificationInput input;
    input.summary = QStringLiteral("closing");
    input.expireTimeout = 500;

    const IngestResult r = store.ingest(input, 100, 1000);
    uint32_t closedId = 0;
    uint32_t closedOrder = 0;
    QVERIFY(store.beginClose(r.handle, &closedId, &closedOrder));
    QCOMPARE(closedId, r.id);
    QCOMPARE(closedOrder, 0u);

    // Removed from live order and lookup, yet still readable for signal listeners.
    QCOMPARE(store.liveCount(), 0u);
    QVERIFY(!store.isAlive(r.handle));
    QVERIFY(!store.findById(r.id).isValid());
    QVERIFY(store.isReadable(r.handle));
    const NotificationCold* closingCold = store.cold(r.handle);
    QVERIFY(closingCold != nullptr);
    QCOMPARE(closingCold->summary, QStringLiteral("closing"));
    QCOMPARE(store.nextDeadlineMs(), NotificationStore::kNoDeadline);

    // Second beginClose is a no-op.
    QVERIFY(!store.beginClose(r.handle));

    store.finalizeClose(r.handle);
    QVERIFY(!store.isReadable(r.handle));
    QCOMPARE(store.cold(r.handle), nullptr);
}

void NotificationStoreTest::senderAuthorizationOnReplace()
{
    NotificationStore store;
    NotificationInput a;
    a.summary = QStringLiteral("owner");
    a.sender = QStringLiteral(":1.10");
    a.expireTimeout = 0;
    const IngestResult ra = store.ingest(a, 0, 1000);

    // Different non-empty sender cannot replace ra.id, so ingest allocates a fresh id.
    NotificationInput b;
    b.replacesId = ra.id;
    b.summary = QStringLiteral("other");
    b.sender = QStringLiteral(":1.20");
    b.expireTimeout = 0;
    const IngestResult rb = store.ingest(b, 0, 1001);
    QVERIFY(!rb.replaced);
    QVERIFY(rb.id != ra.id);
    QCOMPARE(store.liveCount(), 2u);
    const NotificationCold* ownerCold = store.cold(ra.handle);
    QVERIFY(ownerCold != nullptr);
    QCOMPARE(ownerCold->summary, QStringLiteral("owner"));
}

void NotificationStoreTest::steadyStateZeroHeapAllocations()
{
    constexpr uint32_t kCount = 200;
    NotificationStore store;

    // Positive baseline: prove operator new interposition observes allocations
    // made inside libPhosphorServiceNotifications.so.
    {
        AllocCounter reserveAllocs;
        store.reserve(kCount);
#if !PHOSPHOR_NOTIF_STORE_ASAN
        QVERIFY(reserveAllocs.count() > std::size_t{0});
#endif
    }

    NotificationInput input;
    input.appName = QStringLiteral("BenchApp");
    input.appIcon = QStringLiteral("dialog-information");
    input.summary = QStringLiteral("Steady");
    input.body = QStringLiteral("Body text");
    input.actions = {QStringLiteral("default"), QStringLiteral("Open"), QStringLiteral("inline-reply"),
                     QStringLiteral("Reply")};
    input.expireTimeout = 5000;

    const QString replyText = QStringLiteral("ack");
    const QString actionKey = QStringLiteral("default");

    std::vector<NotificationHandle> handles;
    handles.reserve(kCount);
    std::vector<uint32_t> ids;
    ids.reserve(kCount);
    alignas(NotificationHandle) std::array<std::byte, 8192> stackBuf;

    // Warm up slots and tables once.
    for (uint32_t i = 0; i < kCount; ++i) {
        const IngestResult r = store.ingest(input, 1000 + i, 50000);
        handles.push_back(r.handle);
    }
    for (NotificationHandle h : handles)
        QVERIFY(store.close(h));
    handles.clear();

    // Steady-state cycle: ingest, replace, pause/resume, action/reply checks,
    // pmr expiry sweep, and close must make zero heap allocations.
    AllocCounter allocs;
    for (uint32_t i = 0; i < kCount; ++i) {
        const IngestResult r = store.ingest(input, 2000 + i, 60000);
        handles.push_back(r.handle);
        ids.push_back(r.id);
    }
    for (uint32_t id : ids) {
        input.replacesId = id;
        const IngestResult r = store.ingest(input, 3000, 60000);
        QVERIFY(r.replaced);
    }
    input.replacesId = 0;
    for (NotificationHandle h : handles)
        QVERIFY(store.setExpiryPaused(h, true, 3500));
    for (NotificationHandle h : handles)
        QVERIFY(store.setExpiryPaused(h, false, 4000));
    for (NotificationHandle h : handles) {
        QVERIFY(store.checkAction(h, actionKey).valid);
        QVERIFY(store.checkReply(h, replyText).valid);
    }

    std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
    std::pmr::vector<NotificationHandle> expired(&arena);
    expired.reserve(kCount);
    store.collectExpired(20000, expired);
    QCOMPARE(expired.size(), size_t{kCount});

    for (NotificationHandle h : expired)
        QVERIFY(store.close(h));
    QVERIFY(store.isEmpty());

#if !PHOSPHOR_NOTIF_STORE_ASAN
    QCOMPARE(allocs.count(), std::size_t{0});
#endif
}

QTEST_GUILESS_MAIN(NotificationStoreTest)
#include "test_store.moc"
