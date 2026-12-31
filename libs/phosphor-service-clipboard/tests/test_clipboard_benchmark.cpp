// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Benchmark for phosphor-service-clipboard. Measures CPU time and heap
// allocation counts on representative ClipboardHistoryModel workloads. Covers
// capture and eviction at cap, dedup move-to-front on 4 KiB payloads, batch cap
// reduction, and model role reads.

#include "clipboardhistorymodel.h"
#include "iclipboardsource.h"

#include <QTest>

#include <chrono>
#include <cstdlib>
#include <new>
#include <vector>

using namespace PhosphorServiceClipboard;

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_CLIP_BENCH_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_CLIP_BENCH_ASAN 1
#else
#define PHOSPHOR_CLIP_BENCH_ASAN 0
#endif
#else
#define PHOSPHOR_CLIP_BENCH_ASAN 0
#endif

namespace {

#if !PHOSPHOR_CLIP_BENCH_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
thread_local std::size_t t_allocBytes = 0;
#endif

struct AllocScope
{
    AllocScope()
    {
#if !PHOSPHOR_CLIP_BENCH_ASAN
        t_allocCount = 0;
        t_allocBytes = 0;
        t_countAllocs = true;
#endif
    }
    ~AllocScope()
    {
#if !PHOSPHOR_CLIP_BENCH_ASAN
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const
    {
#if !PHOSPHOR_CLIP_BENCH_ASAN
        return t_allocCount;
#else
        return 0;
#endif
    }
    [[nodiscard]] std::size_t bytes() const
    {
#if !PHOSPHOR_CLIP_BENCH_ASAN
        return t_allocBytes;
#else
        return 0;
#endif
    }
};

void logBench(const char* name, int items, long long us, const AllocScope& allocs)
{
#if !PHOSPHOR_CLIP_BENCH_ASAN
    qInfo("[bench] %s (%d items): %lld us, %zu allocs, %zu bytes", name, items, us, allocs.count(), allocs.bytes());
#else
    Q_UNUSED(allocs)
    qInfo("[bench] %s (%d items): %lld us, allocs n/a (ASan)", name, items, us);
#endif
}

// Zero-overhead fake source that answers the one read of each selection.
class BenchClipboardSource final : public IClipboardSource
{
public:
    quint64 read(const QString&, qint64) override
    {
        return ++m_lastId;
    }
    void cancelRead(quint64) override
    {
    }
    bool ownsSelection() const override
    {
        return false;
    }
    void setSelection(const QMap<QString, QByteArray>&) override
    {
    }
    void clearSelection() override
    {
    }

    void push(const QStringList& offered, const QByteArray& bytes)
    {
        m_current = bytes;
        Q_EMIT selectionChanged(offered);
        Q_EMIT readFinished(m_lastId, true, m_current);
    }

private:
    quint64 m_lastId = 0;
    QByteArray m_current;
};

QByteArray makePayload(int id)
{
    // Shared 4 KiB prefix + unique tail so naive byte-by-byte dedup scans
    // through the entire prefix on every comparison.
    QByteArray data(4096, 'a');
    const QByteArray suffix = QByteArray::number(id);
    data.append(suffix);
    return data;
}

constexpr int kCap = 100;

} // namespace

#if !PHOSPHOR_CLIP_BENCH_ASAN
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

class ClipboardBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void benchmarkCaptureAndEvict();
    void benchmarkDedupMoveToFront();
    void benchmarkBatchCapReduction();
    void benchmarkModelRoleReads();
};

void ClipboardBenchmark::benchmarkCaptureAndEvict()
{
    BenchClipboardSource source;
    ClipboardHistoryModel model;
    model.setMaxEntries(kCap);
    model.setSource(&source);

    const QStringList offered = {QStringLiteral("text/plain;charset=utf-8")};
    std::vector<QByteArray> payloads;
    payloads.reserve(kCap * 2);
    for (int i = 0; i < kCap * 2; ++i)
        payloads.push_back(makePayload(i));

    // Warm up to cap.
    for (int i = 0; i < kCap; ++i)
        source.push(offered, payloads[static_cast<size_t>(i)]);
    QCOMPARE(model.rowCount(), kCap);

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = kCap; i < kCap * 2; ++i)
            source.push(offered, payloads[static_cast<size_t>(i)]);
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("captureAndEvict", kCap, static_cast<long long>(us), allocs);
    }

    bool flip = false;
    QBENCHMARK {
        const int base = flip ? 0 : kCap;
        flip = !flip;
        for (int i = 0; i < kCap; ++i)
            source.push(offered, payloads[static_cast<size_t>(base + i)]);
    }
    QCOMPARE(model.rowCount(), kCap);
}

void ClipboardBenchmark::benchmarkDedupMoveToFront()
{
    BenchClipboardSource source;
    ClipboardHistoryModel model;
    model.setMaxEntries(kCap);
    model.setSource(&source);

    const QStringList offered = {QStringLiteral("text/plain;charset=utf-8")};
    std::vector<QByteArray> payloads;
    payloads.reserve(kCap);
    for (int i = 0; i < kCap; ++i) {
        payloads.push_back(makePayload(i));
        source.push(offered, payloads.back());
    }
    QCOMPARE(model.rowCount(), kCap);

    // Warm up dedup path.
    for (int i = 0; i < kCap; ++i)
        source.push(offered, payloads[static_cast<size_t>(i)]);

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < kCap; ++i)
            source.push(offered, payloads[static_cast<size_t>(i)]);
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("dedupMoveToFront", kCap, static_cast<long long>(us), allocs);
    }

    QBENCHMARK {
        for (int i = 0; i < kCap; ++i)
            source.push(offered, payloads[static_cast<size_t>(i)]);
    }
    QCOMPARE(model.rowCount(), kCap);
}

void ClipboardBenchmark::benchmarkBatchCapReduction()
{
    ClipboardHistoryModel model;
    QList<ClipboardEntry> seed;
    seed.reserve(kCap);
    for (int i = 0; i < kCap; ++i) {
        ClipboardEntry e;
        e.content = makePayload(i);
        e.mimeType = QStringLiteral("text/plain;charset=utf-8");
        e.offeredTypes = {e.mimeType};
        e.preview = QStringLiteral("item %1").arg(i);
        e.timestamp = QDateTime::fromMSecsSinceEpoch(1000000 + i);
        seed.append(e);
    }

    // Warm up.
    model.setMaxEntries(kCap);
    model.setEntries(seed);
    QCOMPARE(model.rowCount(), kCap);
    model.setMaxEntries(10);
    QCOMPARE(model.rowCount(), 10);

    {
        model.setMaxEntries(kCap);
        model.setEntries(seed);
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        model.setMaxEntries(10);
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("batchCapReduction", kCap - 10, static_cast<long long>(us), allocs);
    }

    model.setMaxEntries(kCap);
    model.setEntries(seed);
    QBENCHMARK_ONCE {
        model.setMaxEntries(10);
    }
    QCOMPARE(model.rowCount(), 10);
}

void ClipboardBenchmark::benchmarkModelRoleReads()
{
    BenchClipboardSource source;
    ClipboardHistoryModel model;
    model.setMaxEntries(kCap);
    model.setSource(&source);

    const QStringList offered = {QStringLiteral("text/plain;charset=utf-8")};
    for (int i = 0; i < kCap; ++i)
        source.push(offered, makePayload(i));
    QCOMPARE(model.rowCount(), kCap);

    std::size_t sink = 0;
    auto readAll = [&]() {
        for (int row = 0; row < kCap; ++row) {
            const QModelIndex idx = model.index(row);
            sink += static_cast<std::size_t>(model.data(idx, ClipboardHistoryModel::PreviewRole).toString().size());
            sink += static_cast<std::size_t>(model.data(idx, ClipboardHistoryModel::MimeTypeRole).toString().size());
            sink += static_cast<std::size_t>(
                model.data(idx, ClipboardHistoryModel::OfferedTypesRole).toStringList().size());
            sink += model.data(idx, ClipboardHistoryModel::TimestampRole).toDateTime().isValid() ? 1u : 0u;
        }
    };

    readAll(); // warm up

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        readAll();
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("modelRoleReads", kCap * 4, static_cast<long long>(us), allocs);
    }

    QBENCHMARK {
        readAll();
    }
    QVERIFY(sink > 0);
}

QTEST_GUILESS_MAIN(ClipboardBenchmark)
#include "test_clipboard_benchmark.moc"
