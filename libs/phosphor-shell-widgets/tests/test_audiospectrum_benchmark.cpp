// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Benchmark for AudioSpectrum in phosphor-shell-widgets. Measures CPU time
// and C++ operator new allocation counts across frame ingestion, unshared and
// retained QVariantList reads, and consumer activation churn. Note that global
// operator new does not intercept direct malloc calls inside Qt QArrayData.

#include "../src/AudioSpectrum.h"

#include <PhosphorAudio/IAudioSpectrumProvider.h>

#include <QObject>
#include <QTest>
#include <QVariantList>
#include <QVector>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <new>

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_WIDGETS_BENCH_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_WIDGETS_BENCH_ASAN 1
#else
#define PHOSPHOR_WIDGETS_BENCH_ASAN 0
#endif
#else
#define PHOSPHOR_WIDGETS_BENCH_ASAN 0
#endif

namespace {

#if !PHOSPHOR_WIDGETS_BENCH_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
thread_local std::size_t t_allocBytes = 0;
#endif

struct AllocScope
{
    AllocScope()
    {
#if !PHOSPHOR_WIDGETS_BENCH_ASAN
        t_allocCount = 0;
        t_allocBytes = 0;
        t_countAllocs = true;
#endif
    }
    ~AllocScope()
    {
#if !PHOSPHOR_WIDGETS_BENCH_ASAN
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const noexcept
    {
#if !PHOSPHOR_WIDGETS_BENCH_ASAN
        return t_allocCount;
#else
        return 0;
#endif
    }
    [[nodiscard]] std::size_t bytes() const noexcept
    {
#if !PHOSPHOR_WIDGETS_BENCH_ASAN
        return t_allocBytes;
#else
        return 0;
#endif
    }
};

void logBench(const char* name, int ops, long long us, const AllocScope& allocs)
{
#if !PHOSPHOR_WIDGETS_BENCH_ASAN
    qInfo("[bench] %s (%d ops): %lld us, %zu allocs, %zu bytes", name, ops, us, allocs.count(), allocs.bytes());
#else
    Q_UNUSED(allocs)
    qInfo("[bench] %s (%d ops): %lld us, allocs n/a (ASan)", name, ops, us);
#endif
}

class BenchSpectrumProvider final : public PhosphorAudio::IAudioSpectrumProvider
{
public:
    bool isAvailable() const override
    {
        return true;
    }
    void start() override
    {
        ++starts;
        running = true;
    }
    void stop() override
    {
        ++stops;
        running = false;
    }
    bool isRunning() const override
    {
        return running;
    }
    PhosphorAudio::SpectrumOptions options() const override
    {
        return config;
    }
    void setOptions(const PhosphorAudio::SpectrumOptions& value) override
    {
        config = value;
    }
    QVector<float> spectrum() const override
    {
        return {};
    }

    PhosphorAudio::SpectrumOptions config;
    int starts = 0;
    int stops = 0;
    bool running = false;
};

} // namespace

#if !PHOSPHOR_WIDGETS_BENCH_ASAN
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

class TestAudioSpectrumBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void spectrumFrameUpdate()
    {
        BenchSpectrumProvider provider;
        AudioSpectrum spectrum(&provider, nullptr);

        QVector<float> frame(48);
        for (int i = 0; i < frame.size(); ++i)
            frame[i] = static_cast<float>(i) / 48.0f;
        frame[3] = std::numeric_limits<float>::quiet_NaN();
        frame[7] = 1.5f;
        frame[11] = -0.25f;

        // Warm up once before measuring.
        Q_EMIT provider.spectrumUpdated(frame);

        constexpr int kFrames = 1000;
        static bool logged = false;
        if (!logged) {
            logged = true;
            AllocScope allocs;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < kFrames; ++i)
                Q_EMIT provider.spectrumUpdated(frame);
            const auto us =
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
            logBench("spectrumFrameUpdate", kFrames, us, allocs);
        }

        QBENCHMARK {
            for (int i = 0; i < kFrames; ++i)
                Q_EMIT provider.spectrumUpdated(frame);
        }
        QCOMPARE(spectrum.store().sampleCount(), std::size_t{48});
        QCOMPARE(spectrum.store().samples()[3], 0.0f);
        QCOMPARE(spectrum.store().samples()[7], 1.0f);
        QCOMPARE(spectrum.store().samples()[11], 0.0f);
    }

    void spectrumUpdateAndVariantRead()
    {
        BenchSpectrumProvider provider;
        AudioSpectrum spectrum(&provider, nullptr);

        QVector<float> frame(48);
        for (int i = 0; i < frame.size(); ++i)
            frame[i] = static_cast<float>(i) / 48.0f;

        // Warm up the cache without retaining a shared QVariantList handle.
        Q_EMIT provider.spectrumUpdated(frame);
        qsizetype sink = spectrum.samples().size();
        QCOMPARE(sink, qsizetype{48});

        constexpr int kFrames = 1000;
        static bool logged = false;
        if (!logged) {
            logged = true;
            AllocScope allocs;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < kFrames; ++i) {
                Q_EMIT provider.spectrumUpdated(frame);
                sink = spectrum.samples().size();
            }
            const auto us =
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
            logBench("spectrumUpdateAndVariantRead", kFrames, us, allocs);
        }

        QBENCHMARK {
            for (int i = 0; i < kFrames; ++i) {
                Q_EMIT provider.spectrumUpdated(frame);
                sink = spectrum.samples().size();
            }
        }
        QCOMPARE(sink, qsizetype{48});
    }

    void spectrumUpdateAndRetainedVariantRead()
    {
        BenchSpectrumProvider provider;
        AudioSpectrum spectrum(&provider, nullptr);

        QVector<float> frame(48);
        for (int i = 0; i < frame.size(); ++i)
            frame[i] = static_cast<float>(i) / 48.0f;

        Q_EMIT provider.spectrumUpdated(frame);
        QVariantList retained = spectrum.samples();
        QCOMPARE(retained.size(), qsizetype{48});

        constexpr int kFrames = 1000;
        static bool logged = false;
        if (!logged) {
            logged = true;
            AllocScope allocs;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < kFrames; ++i) {
                Q_EMIT provider.spectrumUpdated(frame);
                retained = spectrum.samples();
            }
            const auto us =
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
            logBench("spectrumUpdateAndRetainedVariantRead", kFrames, us, allocs);
        }

        QBENCHMARK {
            for (int i = 0; i < kFrames; ++i) {
                Q_EMIT provider.spectrumUpdated(frame);
                retained = spectrum.samples();
            }
        }
        QCOMPARE(retained.size(), qsizetype{48});
    }

    void consumerToggleChurn()
    {
        BenchSpectrumProvider provider;
        AudioSpectrum spectrum(&provider, nullptr);

        std::array<QObject, 8> consumers;
        for (auto& consumer : consumers) {
            spectrum.setActive(&consumer, true);
            spectrum.setActive(&consumer, false);
        }

        constexpr int kCycles = 200;
        static bool logged = false;
        if (!logged) {
            logged = true;
            AllocScope allocs;
            const auto t0 = std::chrono::steady_clock::now();
            for (int c = 0; c < kCycles; ++c) {
                for (auto& consumer : consumers)
                    spectrum.setActive(&consumer, true);
                for (auto& consumer : consumers)
                    spectrum.setActive(&consumer, false);
            }
            const auto us =
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
            logBench("consumerToggleChurn", kCycles * 16, us, allocs);
        }

        QBENCHMARK {
            for (int c = 0; c < kCycles; ++c) {
                for (auto& consumer : consumers)
                    spectrum.setActive(&consumer, true);
                for (auto& consumer : consumers)
                    spectrum.setActive(&consumer, false);
            }
        }
        QCOMPARE(spectrum.consumers(), 0);
    }
};

QTEST_GUILESS_MAIN(TestAudioSpectrumBenchmark)
#include "test_audiospectrum_benchmark.moc"
