// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNightLight/ColorTemperature.h>
#include <PhosphorServiceNightLight/GammaBackend.h>
#include <PhosphorServiceNightLight/NightLight.h>

#include "schedule.h"

#include <QDateTime>
#include <QTest>
#include <QTimeZone>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <new>
#include <utility>
#include <vector>

using namespace PhosphorServiceNightLight;

#if defined(__SANITIZE_ADDRESS__)
#define NL_BENCH_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define NL_BENCH_UNDER_ASAN 1
#endif
#endif

namespace {

#if !defined(NL_BENCH_UNDER_ASAN)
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

QDateTime utc(int year, int month, int day, int hour, int minute)
{
    return QDateTime(QDate(year, month, day), QTime(hour, minute), QTimeZone::UTC);
}

} // namespace

#if !defined(NL_BENCH_UNDER_ASAN)
#if defined(__GNUC__) && !defined(__clang__)
#define NL_BENCH_NOINLINE __attribute__((noinline))
#else
#define NL_BENCH_NOINLINE
#endif

NL_BENCH_NOINLINE void* operator new(std::size_t size)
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

NL_BENCH_NOINLINE void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

NL_BENCH_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    return std::malloc(size == 0 ? 1 : size);
}

NL_BENCH_NOINLINE void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return ::operator new(size, std::nothrow);
}

NL_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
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

NL_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return ::operator new(size, alignment);
}

NL_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

NL_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return ::operator new(size, alignment, std::nothrow);
}

NL_BENCH_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

NL_BENCH_NOINLINE void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

NL_BENCH_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

NL_BENCH_NOINLINE void operator delete[](void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

NL_BENCH_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

NL_BENCH_NOINLINE void operator delete[](void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

NL_BENCH_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}

NL_BENCH_NOINLINE void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class BenchBackend final : public GammaBackend
{
    Q_OBJECT

public:
    bool isAvailable() const override
    {
        return true;
    }
    void setActive(bool value) override
    {
        active = value;
    }
    void setWhitePoint(const WhitePoint& value) override
    {
        white = value;
    }
    void retry() override
    {
    }

    bool active = false;
    WhitePoint white;
};

class TestNightLightBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void whitePointSweep()
    {
        // Warm static tables.
        (void)whitePoint(4500);

        double acc = 0.0;
        QBENCHMARK {
            for (int k = ColorTemperature::Minimum; k <= ColorTemperature::Maximum; k += 50) {
                const WhitePoint wp = whitePoint(k);
                acc += wp.red + wp.green + wp.blue;
            }
        }
        QVERIFY(acc > 0.0);
    }

    void whitePointSweepAllocs()
    {
#if defined(NL_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        (void)whitePoint(4500);
        double acc = 0.0;
        AllocScope scope;
        for (int k = ColorTemperature::Minimum; k <= ColorTemperature::Maximum; k += 50) {
            const WhitePoint wp = whitePoint(k);
            acc += wp.red + wp.green + wp.blue;
        }
        scope.finish();
        QVERIFY(acc > 0.0);
        qInfo("BENCH whitePointSweep: allocs=%llu bytes=%llu", static_cast<unsigned long long>(scope.count),
              static_cast<unsigned long long>(scope.bytes));
#endif
    }

    void gammaTableGeneration()
    {
        const WhitePoint wp = whitePoint(3800);
        qsizetype totalBytes = 0;
        QBENCHMARK {
            for (int frame = 0; frame < 60; ++frame) {
                const QByteArray table = gammaTable(wp, 1024);
                totalBytes += table.size();
            }
        }
        QVERIFY(totalBytes > 0);
    }

    void writeGammaTableReuseBuffer()
    {
        const WhitePoint wp = whitePoint(3800);
        std::vector<quint16> buffer(1024 * 3);
        quint64 sum = 0;
        QBENCHMARK {
            for (int frame = 0; frame < 60; ++frame) {
                if (writeGammaTable(wp, 1024, buffer)) {
                    sum += buffer.back();
                }
            }
        }
        QVERIFY(sum > 0);
    }

    void scheduleEvaluateHours()
    {
        const Schedule::Hours hours{QTime(20, 0), QTime(6, 0), 30 * 60};
        const QDateTime base = utc(2026, 5, 4, 0, 0);
        double acc = 0.0;
        QBENCHMARK {
            for (int step = 0; step < 96; ++step) {
                const Schedule::Phase p = Schedule::evaluateHours(hours, base.addSecs(step * 900));
                acc += p.night;
            }
        }
        QVERIFY(acc > 0.0);
    }

    void scheduleEvaluateHoursAllocs()
    {
#if defined(NL_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        const Schedule::Hours hours{QTime(20, 0), QTime(6, 0), 30 * 60};
        const QDateTime base = utc(2026, 5, 4, 0, 0);
        double acc = 0.0;
        AllocScope scope;
        for (int step = 0; step < 96; ++step) {
            const Schedule::Phase p = Schedule::evaluateHours(hours, base.addSecs(step * 900));
            acc += p.night;
        }
        scope.finish();
        QVERIFY(acc > 0.0);
        qInfo("BENCH scheduleEvaluateHours: allocs=%llu bytes=%llu", static_cast<unsigned long long>(scope.count),
              static_cast<unsigned long long>(scope.bytes));
#endif
    }

    void scheduleEvaluateLocation()
    {
        const QDateTime londonDay = utc(2024, 6, 21, 12, 0);
        const QDateTime londonDusk = utc(2024, 6, 21, 20, 45);
        const QDateTime svalbardPolar = utc(2024, 12, 21, 11, 0);

        double acc = 0.0;
        QBENCHMARK {
            acc += Schedule::evaluateLocation(51.5074, -0.1278, londonDay).night;
            acc += Schedule::evaluateLocation(51.5074, -0.1278, londonDusk).night;
            acc += Schedule::evaluateLocation(78.22, 15.65, svalbardPolar).night;
        }
        QVERIFY(acc > 0.0);
    }

    void scheduleEvaluateLocationAllocs()
    {
#if defined(NL_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        const QDateTime londonDay = utc(2024, 6, 21, 12, 0);
        const QDateTime londonDusk = utc(2024, 6, 21, 20, 45);
        const QDateTime svalbardPolar = utc(2024, 12, 21, 11, 0);

        double acc = 0.0;
        AllocScope scope;
        acc += Schedule::evaluateLocation(51.5074, -0.1278, londonDay).night;
        acc += Schedule::evaluateLocation(51.5074, -0.1278, londonDusk).night;
        acc += Schedule::evaluateLocation(78.22, 15.65, svalbardPolar).night;
        scope.finish();
        QVERIFY(acc > 0.0);
        qInfo("BENCH scheduleEvaluateLocation: allocs=%llu bytes=%llu", static_cast<unsigned long long>(scope.count),
              static_cast<unsigned long long>(scope.bytes));
#endif
    }

    void nightLightInhibitAndRefreshChurn()
    {
        const QDateTime base = utc(2026, 5, 4, 20, 10);
        QDateTime now = base;
        auto backend = std::make_unique<BenchBackend>();
        NightLight light(std::move(backend), [&now]() {
            return now;
        });
        light.setFadeDuration(0);
        light.setMode(NightLight::Mode::Hours);
        QVERIFY(light.setHours(QTime(20, 0), QTime(6, 0)));
        light.setEnabled(true);

        quint64 sumTemp = 0;
        QBENCHMARK {
            now = base;
            for (int i = 0; i < 40; ++i) {
                const uint c1 = light.inhibit(false);
                const uint c2 = light.inhibit(true);
                sumTemp += static_cast<quint64>(light.currentTemperature());
                light.uninhibit(c1);
                light.uninhibit(c2);
                now = now.addSecs(10);
                light.refresh();
                sumTemp += static_cast<quint64>(light.currentTemperature());
            }
        }
        QVERIFY(sumTemp > 0);
    }
};

QTEST_GUILESS_MAIN(TestNightLightBenchmark)
#include "test_nightlight_benchmark.moc"
