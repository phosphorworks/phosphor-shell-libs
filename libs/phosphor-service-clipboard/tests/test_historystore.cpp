// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Unit tests for the QObject-free data-oriented ClipboardHistoryStore.
// Covers generational handles, dense swap-and-pop, hash-prefiltered dedup,
// ASCII and Unicode preview equivalence, batch cap eviction, and zero
// steady-state heap allocations.

#include <PhosphorServiceClipboard/ClipboardHistoryStore.h>

#include <QTest>

#include <cstddef>
#include <cstdlib>
#include <new>
#include <vector>

using namespace PhosphorServiceClipboard;

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_CLIP_STORE_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_CLIP_STORE_ASAN 1
#else
#define PHOSPHOR_CLIP_STORE_ASAN 0
#endif
#else
#define PHOSPHOR_CLIP_STORE_ASAN 0
#endif

namespace {

#if !PHOSPHOR_CLIP_STORE_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
#endif

struct AllocCounter
{
    AllocCounter()
    {
#if !PHOSPHOR_CLIP_STORE_ASAN
        t_allocCount = 0;
        t_countAllocs = true;
#endif
    }
    ~AllocCounter()
    {
#if !PHOSPHOR_CLIP_STORE_ASAN
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const
    {
#if !PHOSPHOR_CLIP_STORE_ASAN
        return t_allocCount;
#else
        return 0;
#endif
    }
};

} // namespace

#if !PHOSPHOR_CLIP_STORE_ASAN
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

class ClipboardHistoryStoreTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void generationalHandlesRejectStaleLookups();
    void swapAndPopAndEvictionPreserveOrder();
    void dedupAndPromoteToFront();
    void makePreviewMatchesSimplifiedAcrossAsciiAndUnicode_data();
    void makePreviewMatchesSimplifiedAcrossAsciiAndUnicode();
    void binaryPreviewUsesPlaceholder();
    void steadyStateZeroHeapAllocations();
};

void ClipboardHistoryStoreTest::generationalHandlesRejectStaleLookups()
{
    ClipboardHistoryStore store;
    const QString mime = QStringLiteral("text/plain;charset=utf-8");
    const ClipboardHandle first =
        store.prependNew(QByteArray("first"), mime, {mime}, QStringLiteral("first"), 1000, false);
    QVERIFY(first.isValid());
    QVERIFY(store.isAlive(first));
    QCOMPARE(store.contentSize(first), std::optional<qsizetype>{5});
    QCOMPARE(store.timestampMs(first), std::optional<int64_t>{1000});
    QCOMPARE(store.timestamp(first), QDateTime::fromMSecsSinceEpoch(1000));
    QCOMPARE(store.isSensitive(first), std::optional<bool>{false});

    QVERIFY(store.removeAtRow(0));
    QVERIFY(!store.isAlive(first));
    QCOMPARE(store.cold(first), nullptr);
    QCOMPARE(store.contentSize(first), std::nullopt);
    QCOMPARE(store.timestampMs(first), std::nullopt);
    QCOMPARE(store.isSensitive(first), std::nullopt);
    QVERIFY(!store.timestamp(first).isValid());

    // Reusing the freed slot increments the generation so stale handles stay invalid.
    const ClipboardHandle second =
        store.prependNew(QByteArray("second"), mime, {mime}, QStringLiteral("second"), 2000, false);
    QCOMPARE(second.index, first.index);
    QVERIFY(second.generation != first.generation);
    QVERIFY(!store.isAlive(first));
    QVERIFY(store.isAlive(second));
    const ClipboardCold* c = store.cold(second);
    QVERIFY(c != nullptr);
    QCOMPARE(c->preview, QStringLiteral("second"));
}

void ClipboardHistoryStoreTest::swapAndPopAndEvictionPreserveOrder()
{
    ClipboardHistoryStore store;
    const QString mime = QStringLiteral("text/plain");
    std::vector<ClipboardHandle> handles;
    for (int i = 0; i < 8; ++i) {
        const QByteArray bytes = QByteArray::number(i);
        const QString preview = QString::number(i);
        handles.push_back(store.appendExisting(bytes, mime, {mime}, preview, 1000 + i, false));
    }

    // Remove middle and front rows to exercise swap-and-pop across dense tables.
    QVERIFY(store.removeAtRow(0));
    QVERIFY(store.removeAtRow(2));
    QCOMPARE(store.count(), 6u);
    QVERIFY(!store.isAlive(handles[0]));
    QVERIFY(!store.isAlive(handles[3]));

    // Lower cap and evict tail in one batch.
    store.setMaxEntries(3);
    QCOMPARE(store.evictTailToCap(), 3u);
    QCOMPARE(store.count(), 3u);

    const std::vector<QString> expected = {QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("4")};
    for (uint32_t row = 0; row < 3; ++row) {
        const ClipboardHandle h = store.handleAtRow(row);
        QVERIFY(store.isAlive(h));
        const ClipboardCold* c = store.cold(h);
        QVERIFY(c != nullptr);
        QCOMPARE(c->preview, expected[row]);
    }
}

void ClipboardHistoryStoreTest::dedupAndPromoteToFront()
{
    ClipboardHistoryStore store;
    const QString mimeText = QStringLiteral("text/plain;charset=utf-8");
    const QString mimePng = QStringLiteral("image/png");

    const ClipboardHandle hA =
        store.prependNew(QByteArray("alpha"), mimeText, {mimeText}, QStringLiteral("alpha"), 100);
    const ClipboardHandle hB = store.prependNew(QByteArray("beta"), mimeText, {mimeText}, QStringLiteral("beta"), 200);
    const ClipboardHandle hPng =
        store.prependNew(QByteArray("alpha"), mimePng, {mimePng}, QStringLiteral("[img]"), 300);

    // Order is [hPng, hB, hA]. Dedup keys on both content and MIME type.
    QCOMPARE(store.findDuplicateRow(QByteArray("alpha"), mimeText), 2u);
    QCOMPARE(store.findDuplicateRow(QByteArray("alpha"), mimePng), 0u);
    QCOMPARE(store.findDuplicateRow(QByteArray("missing"), mimeText), ClipboardHandle::kInvalidIndex);

    QVERIFY(store.promoteRowToFront(2, {mimeText, QStringLiteral("text/plain")}, 999));
    QCOMPARE(store.handleAtRow(0), hA);
    QCOMPARE(store.handleAtRow(1), hPng);
    QCOMPARE(store.handleAtRow(2), hB);
    QCOMPARE(store.timestampMs(hA), std::optional<int64_t>{999});
    QCOMPARE(store.timestamp(hA), QDateTime::fromMSecsSinceEpoch(999));
}

void ClipboardHistoryStoreTest::makePreviewMatchesSimplifiedAcrossAsciiAndUnicode_data()
{
    QTest::addColumn<QByteArray>("sample");
    QTest::newRow("empty") << QByteArray("");
    QTest::newRow("whitespaceOnly") << QByteArray("   \t\n\r  ");
    QTest::newRow("collapsedWhitespace") << QByteArray("  hello\t\nworld  ");
    QTest::newRow("exactMaxAscii") << QByteArray(120, 'x');
    QTest::newRow("exactMaxWithTrailingSpace") << (QByteArray(120, 'x') + QByteArray("   \n\t "));
    QTest::newRow("boundarySpaceBeforeTail") << (QByteArray(119, 'x') + QByteArray(" y"));
    QTest::newRow("oneOverMaxAscii") << (QByteArray(120, 'x') + QByteArray("y"));
    QTest::newRow("multilineTruncated") << (QByteArray("line one\nline two\t") + QByteArray(200, 'z'));
    QTest::newRow("utf8Short") << QByteArray("caf\xc3\xa9\n\tlatte");
    QTest::newRow("exactMaxWithTrailingNbsp") << (QByteArray(120, 'a') + QByteArray(" \xc2\xa0"));
    QTest::newRow("oneOverMaxWithUtf8") << (QByteArray(120, 'a') + QByteArray(" \xc3\xa9"));
}

void ClipboardHistoryStoreTest::makePreviewMatchesSimplifiedAcrossAsciiAndUnicode()
{
    QFETCH(QByteArray, sample);
    const QString mime = QStringLiteral("text/plain;charset=utf-8");
    QString expected = QString::fromUtf8(sample).simplified();
    if (expected.size() > 120)
        expected = expected.left(120) + QStringLiteral("...");
    QCOMPARE(ClipboardHistoryStore::makePreview(sample, mime), expected);
}

void ClipboardHistoryStoreTest::binaryPreviewUsesPlaceholder()
{
    QCOMPARE(ClipboardHistoryStore::makePreview(QByteArray("12345"), QStringLiteral("image/png")),
             QStringLiteral("[image/png, 5 bytes]"));
}

void ClipboardHistoryStoreTest::steadyStateZeroHeapAllocations()
{
    constexpr uint32_t kCap = 100;
    ClipboardHistoryStore store;
    store.setMaxEntries(kCap);

    // Positive baseline verifying operator new interposition observes allocations
    // made inside libPhosphorServiceClipboard.so.
    {
        AllocCounter reserveAllocs;
        store.reserve(kCap + 1);
#if !PHOSPHOR_CLIP_STORE_ASAN
        QVERIFY(reserveAllocs.count() > std::size_t{0});
#endif
    }

    const QString mime = QStringLiteral("text/plain;charset=utf-8");
    const QStringList offered = {mime};
    std::vector<QByteArray> payloads;
    std::vector<QString> previews;
    payloads.reserve(kCap * 2);
    previews.reserve(kCap * 2);
    for (uint32_t i = 0; i < kCap * 2; ++i) {
        payloads.push_back(QByteArray(512, 'k') + QByteArray::number(i));
        previews.push_back(ClipboardHistoryStore::makePreview(payloads.back(), mime));
    }

    // Warm up slots and tables to capacity + 1 (peak during prepend before evict).
    for (uint32_t i = 0; i < kCap + 1; ++i)
        Q_UNUSED(store.prependNew(payloads[i], mime, offered, previews[i], 1000 + i));
    QCOMPARE(store.evictTailToCap(), 1u);
    store.clear();

    // Steady-state cycle: prepend + evict, dedup lookup + promote, remove, and clear.
    AllocCounter allocs;
    for (uint32_t i = 0; i < kCap; ++i)
        Q_UNUSED(store.prependNew(payloads[i], mime, offered, previews[i], 2000 + i));
    for (uint32_t i = 0; i < kCap; ++i) {
        const uint32_t row = store.findDuplicateRow(payloads[i], mime);
        QVERIFY(row != ClipboardHandle::kInvalidIndex);
        QVERIFY(store.promoteRowToFront(row, offered, 3000 + i));
    }
    for (uint32_t i = kCap; i < kCap * 2; ++i) {
        QCOMPARE(store.findDuplicateRow(payloads[i], mime), ClipboardHandle::kInvalidIndex);
        Q_UNUSED(store.prependNew(payloads[i], mime, offered, previews[i], 4000 + i));
        QCOMPARE(store.evictTailToCap(), 1u);
    }
    QVERIFY(store.removeAtRow(0));
    store.clear();
    QVERIFY(store.isEmpty());

#if !PHOSPHOR_CLIP_STORE_ASAN
    QCOMPARE(allocs.count(), std::size_t{0});
#endif
}

QTEST_GUILESS_MAIN(ClipboardHistoryStoreTest)
#include "test_historystore.moc"
