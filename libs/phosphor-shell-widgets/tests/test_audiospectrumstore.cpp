// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Unit tests for the QObject-free AudioSpectrumStore. Covers generational
// consumer handles, active transition edges, sample sanitization, linear
// interpolation, and zero steady-state heap allocations.

#include "../src/AudioSpectrumStore.h"

#include <QTest>

#include <array>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <new>
#include <utility>
#include <vector>

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_WIDGETS_STORE_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_WIDGETS_STORE_ASAN 1
#else
#define PHOSPHOR_WIDGETS_STORE_ASAN 0
#endif
#else
#define PHOSPHOR_WIDGETS_STORE_ASAN 0
#endif

namespace {

#if !PHOSPHOR_WIDGETS_STORE_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
#endif

struct AllocCounter
{
    AllocCounter()
    {
#if !PHOSPHOR_WIDGETS_STORE_ASAN
        t_allocCount = 0;
        t_countAllocs = true;
#endif
    }
    ~AllocCounter()
    {
#if !PHOSPHOR_WIDGETS_STORE_ASAN
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const noexcept
    {
#if !PHOSPHOR_WIDGETS_STORE_ASAN
        return t_allocCount;
#else
        return 0;
#endif
    }
};

} // namespace

#if !PHOSPHOR_WIDGETS_STORE_ASAN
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

class TestAudioSpectrumStore : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void generationalHandlesRejectStaleLookup()
    {
        AudioSpectrumStore store;
        const auto first = store.registerConsumer();
        QVERIFY(!first.isNull());
        QVERIFY(store.isValid(first));
        QVERIFY(!store.isActive(first));

        const auto activate = store.setConsumerActive(first, true);
        QCOMPARE(activate.capture, SpectrumCaptureTransition::Start);
        QVERIFY(activate.countChanged);
        QCOMPARE(store.activeConsumerCount(), 1u);

        const auto release = store.unregisterConsumer(first);
        QCOMPARE(release.capture, SpectrumCaptureTransition::Stop);
        QVERIFY(release.countChanged);
        QCOMPARE(store.activeConsumerCount(), 0u);
        QVERIFY(!store.isValid(first));
        QVERIFY(!store.isActive(first));

        // Slot index is reused with an incremented generation.
        const auto second = store.registerConsumer();
        QCOMPARE(second.index, first.index);
        QVERIFY(second.generation != first.generation);
        QVERIFY(!store.isValid(first));
        QVERIFY(store.isValid(second));

        // Mutating with the stale handle is a no-op.
        const auto staleActivate = store.setConsumerActive(first, true);
        QCOMPARE(staleActivate.capture, SpectrumCaptureTransition::None);
        QVERIFY(!staleActivate.countChanged);
        QVERIFY(!store.isActive(second));

        const auto staleUnregister = store.unregisterConsumer(first);
        QCOMPARE(staleUnregister.capture, SpectrumCaptureTransition::None);
        QVERIFY(!staleUnregister.countChanged);
        QVERIFY(store.isValid(second));
    }

    void consumerTransitionsFollowRefcountEdges()
    {
        AudioSpectrumStore store;
        const auto a = store.registerConsumer();
        const auto b = store.registerConsumer();

        // Activating the first consumer starts capture.
        auto res = store.setConsumerActive(a, true);
        QCOMPARE(res.capture, SpectrumCaptureTransition::Start);
        QVERIFY(res.countChanged);

        // Idempotent activation produces no transition.
        res = store.setConsumerActive(a, true);
        QCOMPARE(res.capture, SpectrumCaptureTransition::None);
        QVERIFY(!res.countChanged);

        // Second consumer raises count without restarting capture.
        res = store.setConsumerActive(b, true);
        QCOMPARE(res.capture, SpectrumCaptureTransition::None);
        QVERIFY(res.countChanged);
        QCOMPARE(store.activeConsumerCount(), 2u);

        // Deactivating one keeps capture running.
        res = store.setConsumerActive(a, false);
        QCOMPARE(res.capture, SpectrumCaptureTransition::None);
        QVERIFY(res.countChanged);
        QCOMPARE(store.activeConsumerCount(), 1u);

        // Deactivating the last active consumer stops capture.
        res = store.setConsumerActive(b, false);
        QCOMPARE(res.capture, SpectrumCaptureTransition::Stop);
        QVERIFY(res.countChanged);
        QCOMPARE(store.activeConsumerCount(), 0u);

        // Unregistering an inactive consumer changes nothing.
        res = store.unregisterConsumer(a);
        QCOMPARE(res.capture, SpectrumCaptureTransition::None);
        QVERIFY(!res.countChanged);

        // Re-activate two consumers and verify unregistering one keeps capture running.
        const auto c = store.registerConsumer();
        QCOMPARE(store.setConsumerActive(b, true).capture, SpectrumCaptureTransition::Start);
        QCOMPARE(store.setConsumerActive(c, true).capture, SpectrumCaptureTransition::None);
        QCOMPARE(store.activeConsumerCount(), 2u);

        res = store.unregisterConsumer(b);
        QCOMPARE(res.capture, SpectrumCaptureTransition::None);
        QVERIFY(res.countChanged);
        QCOMPARE(store.activeConsumerCount(), 1u);

        // Unregistering the last active consumer stops capture.
        res = store.unregisterConsumer(c);
        QCOMPARE(res.capture, SpectrumCaptureTransition::Stop);
        QVERIFY(res.countChanged);
        QCOMPARE(store.activeConsumerCount(), 0u);
    }

    void moveOperationsResetMovedFromState()
    {
        AudioSpectrumStore source;
        const auto h = source.registerConsumer();
        QCOMPARE(source.setConsumerActive(h, true).capture, SpectrumCaptureTransition::Start);
        const std::array<float, 2> raw{0.25f, 0.75f};
        source.updateSamples(raw);

        AudioSpectrumStore moved(std::move(source));
        QCOMPARE(moved.activeConsumerCount(), 1u);
        QVERIFY(moved.isActive(h));
        QCOMPARE(moved.sampleCount(), std::size_t{2});

        // Moved-from store is empty and safely reusable.
        QCOMPARE(source.activeConsumerCount(), 0u);
        QCOMPARE(source.sampleCount(), std::size_t{0});
        QVERIFY(!source.isValid(h));
        const auto fresh = source.registerConsumer();
        const auto start = source.setConsumerActive(fresh, true);
        QCOMPARE(start.capture, SpectrumCaptureTransition::Start);
        QVERIFY(start.countChanged);
        QCOMPARE(source.setConsumerActive(fresh, false).capture, SpectrumCaptureTransition::Stop);

        // Move assignment transfers state and clears source.
        AudioSpectrumStore assigned;
        assigned = std::move(moved);
        QCOMPARE(assigned.activeConsumerCount(), 1u);
        QCOMPARE(assigned.sampleCount(), std::size_t{2});
        QCOMPARE(moved.activeConsumerCount(), 0u);
        QCOMPARE(moved.sampleCount(), std::size_t{0});
    }

    void sanitizesBoundsAndInterpolatesSamples()
    {
        AudioSpectrumStore store;
        QCOMPARE(store.sampleCount(), std::size_t{0});
        QCOMPARE(store.sampleAt(0.5f), 0.0f);
        const SpectrumConsumerHandle zeroGen{0, 0};
        QVERIFY(zeroGen.isNull());

        const std::array<float, 5> raw{
            -1.0f, 0.25f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 2.5f,
        };
        store.updateSamples(raw);
        QCOMPARE(store.sampleCount(), std::size_t{5});
        const auto span = store.samples();
        QCOMPARE(span[0], 0.0f);
        QCOMPARE(span[1], 0.25f);
        QCOMPARE(span[2], 0.0f);
        QCOMPARE(span[3], 0.0f);
        QCOMPARE(span[4], 1.0f);

        // Linear interpolation (symmetric and asymmetric) and edge clamping.
        QCOMPARE(store.sampleAt(-0.5f), 0.0f);
        QCOMPARE(store.sampleAt(0.0f), 0.0f);
        QCOMPARE(store.sampleAt(0.0625f), 0.0625f);
        QCOMPARE(store.sampleAt(0.125f), 0.125f);
        QCOMPARE(store.sampleAt(1.0f), 1.0f);
        QCOMPARE(store.sampleAt(2.0f), 1.0f);
        QCOMPARE(store.sampleAt(std::numeric_limits<float>::quiet_NaN()), 0.0f);

        // Single-sample interpolation returns that sample directly.
        const std::array<float, 1> single{0.6f};
        store.updateSamples(single);
        QCOMPARE(store.sampleAt(0.0f), 0.6f);
        QCOMPARE(store.sampleAt(0.5f), 0.6f);
        QCOMPARE(store.sampleAt(1.0f), 0.6f);

        // Input longer than kMaxSamples truncates at kMaxSamples.
        std::vector<float> large(200, 0.4f);
        store.updateSamples(large);
        QCOMPARE(store.sampleCount(), AudioSpectrumStore::kMaxSamples);

        store.clearSamples();
        QCOMPARE(store.sampleCount(), std::size_t{0});
        QVERIFY(store.samples().empty());
    }

    void zeroSteadyStateHeapAllocations()
    {
#if PHOSPHOR_WIDGETS_STORE_ASAN
        QSKIP("Global operator new interposition is disabled under ASan");
#else
        AudioSpectrumStore store;
        // Verify global operator new interposition fires on store reserve.
        {
            AllocCounter baseline;
            store.reserveConsumers(16);
            QVERIFY(baseline.count() >= std::size_t{1});
        }

        std::array<float, 48> frame{};
        for (std::size_t i = 0; i < frame.size(); ++i)
            frame[i] = static_cast<float>(i) / 48.0f;

        AllocCounter steady;
        for (int iter = 0; iter < 500; ++iter) {
            const auto h1 = store.registerConsumer();
            const auto h2 = store.registerConsumer();
            (void)store.setConsumerActive(h1, true);
            (void)store.setConsumerActive(h2, true);
            store.updateSamples(frame);
            const float mid = store.sampleAt(0.5f);
            QVERIFY(mid > 0.0f);
            (void)store.setConsumerActive(h1, false);
            (void)store.unregisterConsumer(h1);
            (void)store.unregisterConsumer(h2);
            store.clearSamples();
        }
        QCOMPARE(steady.count(), std::size_t{0});
#endif
    }
};

QTEST_GUILESS_MAIN(TestAudioSpectrumStore)
#include "test_audiospectrumstore.moc"
