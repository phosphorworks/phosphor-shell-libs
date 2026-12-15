// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNightLight/ColorTemperature.h>
#include <PhosphorServiceNightLight/GammaBackend.h>
#include <PhosphorServiceNightLight/NightLight.h>
#include <PhosphorServiceNightLight/NightLightStore.h>

#include <QDateTime>
#include <QSignalSpy>
#include <QTest>
#include <QTimeZone>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <utility>
#include <vector>

using namespace PhosphorServiceNightLight;

#if defined(__SANITIZE_ADDRESS__)
#define NL_STORE_TEST_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define NL_STORE_TEST_UNDER_ASAN 1
#endif
#endif

namespace {

#if !defined(NL_STORE_TEST_UNDER_ASAN)
thread_local bool g_trackAllocs = false;
thread_local uint64_t g_allocCount = 0;

struct AllocCounterScope
{
    uint64_t count = 0;

    AllocCounterScope()
    {
        g_allocCount = 0;
        g_trackAllocs = true;
    }

    ~AllocCounterScope()
    {
        g_trackAllocs = false;
        count = g_allocCount;
    }

    void finish()
    {
        g_trackAllocs = false;
        count = g_allocCount;
    }
};
#endif

QDateTime utc(int year, int month, int day, int hour, int minute)
{
    return QDateTime(QDate(year, month, day), QTime(hour, minute), QTimeZone::UTC);
}

} // namespace

#if !defined(NL_STORE_TEST_UNDER_ASAN)
#if defined(__GNUC__) && !defined(__clang__)
#define NL_STORE_TEST_NOINLINE __attribute__((noinline))
#else
#define NL_STORE_TEST_NOINLINE
#endif

NL_STORE_TEST_NOINLINE void* operator new(std::size_t size)
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    void* ptr = std::malloc(size == 0 ? 1 : size);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

NL_STORE_TEST_NOINLINE void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

NL_STORE_TEST_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    return std::malloc(size == 0 ? 1 : size);
}

NL_STORE_TEST_NOINLINE void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return ::operator new(size, std::nothrow);
}

NL_STORE_TEST_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

NL_STORE_TEST_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return ::operator new(size, alignment);
}

NL_STORE_TEST_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

NL_STORE_TEST_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment,
                                            const std::nothrow_t&) noexcept
{
    return ::operator new(size, alignment, std::nothrow);
}

NL_STORE_TEST_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

NL_STORE_TEST_NOINLINE void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

NL_STORE_TEST_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

NL_STORE_TEST_NOINLINE void operator delete[](void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

NL_STORE_TEST_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

NL_STORE_TEST_NOINLINE void operator delete[](void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

NL_STORE_TEST_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}

NL_STORE_TEST_NOINLINE void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class ReentrantTestBackend final : public GammaBackend
{
    Q_OBJECT

public:
    bool isAvailable() const override
    {
        return available;
    }
    void setActive(bool value) override
    {
        active = value;
        if (auto cb = onSetActive) {
            cb(value);
        }
    }
    void setWhitePoint(const WhitePoint& value) override
    {
        white = value;
        if (auto cb = onSetWhitePoint) {
            cb(value);
        }
    }
    void retry() override
    {
    }

    void setAvailable(bool value)
    {
        if (available == value) {
            return;
        }
        available = value;
        Q_EMIT availableChanged();
    }

    bool available = true;
    bool active = false;
    WhitePoint white;
    std::function<void(bool)> onSetActive;
    std::function<void(const WhitePoint&)> onSetWhitePoint;
};

class TestNightLightStore : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void generationalInhibitionSlotsAndABA()
    {
        NightLightStore store;
        const uint32_t c1 = store.addInhibition(false);
        const uint32_t c2 = store.addInhibition(true);
        QVERIFY(c1 != 0u);
        QVERIFY(c2 != 0u);
        QVERIFY(c1 != c2);
        QCOMPARE(store.inhibitionCount(), 2u);
        QCOMPARE(store.temporaryInhibitionCount(), 1u);
        QVERIFY(store.hasInhibition(c1));
        QVERIFY(store.hasInhibition(c2));

        // Remove first slot and confirm stale cookie cannot remove reused slot.
        QVERIFY(store.removeInhibition(c1));
        QVERIFY(!store.hasInhibition(c1));
        QVERIFY(!store.removeInhibition(c1));
        QVERIFY(!store.removeInhibition(0u));
        QCOMPARE(store.inhibitionCount(), 1u);

        const uint32_t c3 = store.addInhibition(false);
        QCOMPARE(c3 & 0xFFFFu, c1 & 0xFFFFu);
        QVERIFY(c3 != c1);
        QVERIFY(!store.hasInhibition(c1));
        QVERIFY(!store.removeInhibition(c1));
        QVERIFY(store.hasInhibition(c3));

        // Temporary inhibition expires at resumeAt without affecting permanent ones.
        QVERIFY(store.setHours(QTime(20, 0), QTime(6, 0)));
        (void)store.setEnabled(true);
        (void)store.setAvailable(true);
        (void)store.evaluate(utc(2026, 5, 4, 23, 0));
        QCOMPARE(store.temporaryInhibitionCount(), 1u);
        QVERIFY(store.hot().inhibited());

        (void)store.evaluate(utc(2026, 5, 5, 6, 0));
        QCOMPARE(store.temporaryInhibitionCount(), 0u);
        QVERIFY(!store.hasInhibition(c2));
        QVERIFY(store.hasInhibition(c3));
        QCOMPARE(store.inhibitionCount(), 1u);

        QVERIFY(store.removeInhibition(c3));
        QCOMPARE(store.inhibitionCount(), 0u);
    }

    void writeGammaTableMatchesGammaTableAndValidatesBounds()
    {
        const WhitePoint wp = whitePoint(3500);
        constexpr quint32 kSize = 256;
        const QByteArray expected = gammaTable(wp, kSize);

        std::vector<quint16> buffer(kSize * 3);
        QVERIFY(writeGammaTable(wp, kSize, buffer));
        QCOMPARE(std::memcmp(buffer.data(), expected.constData(), static_cast<std::size_t>(expected.size())), 0);

        // Bounds checks reject size < 2 or undersized destination spans.
        QVERIFY(!writeGammaTable(wp, 0, buffer));
        QVERIFY(!writeGammaTable(wp, 1, buffer));
        std::array<quint16, 5> tooSmall{};
        QVERIFY(!writeGammaTable(wp, 2, tooSmall));
        std::array<quint16, 6> exactMin{};
        QVERIFY(writeGammaTable(wp, 2, exactMin));
    }

    void zeroAllocSteadyStateOperations()
    {
#if defined(NL_STORE_TEST_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        NightLightStore store;
        (void)store.setAvailable(true);
        (void)store.setEnabled(true);
        (void)store.setMode(ScheduleMode::Hours);
        (void)store.setHours(QTime(20, 0), QTime(6, 0));
        (void)store.setFadeDuration(1000);

        // Cross-DSO positive baseline: first inhibition slot vector growth allocates inside
        // libPhosphorServiceNightLight, while seeded lives on the stack.
        {
            std::array<uint32_t, 16> seeded{};
            AllocCounterScope baseline;
            for (std::size_t i = 0; i < seeded.size(); ++i) {
                seeded[i] = store.addInhibition(false);
            }
            baseline.finish();
            QVERIFY2(baseline.count > 0, "Cross-DSO allocation counter did not observe library heap allocations");

            // Removing newly added inhibitions immediately (with no prior remove warmup) must not allocate.
            AllocCounterScope firstRemove;
            for (uint32_t c : seeded) {
                const bool removed = store.removeInhibition(c);
                if (!removed) {
                    firstRemove.finish();
                    QFAIL("Expected seeded inhibition to be removable");
                }
            }
            firstRemove.finish();
            QCOMPARE(firstRemove.count, uint64_t(0));
        }

        // Warm static spectrum table and reusable ramp buffer.
        const WhitePoint warm = whitePoint(4200);
        std::array<quint16, 256 * 3> ramp{};
        QVERIFY(writeGammaTable(warm, 256, ramp));
        const QDateTime evening = utc(2026, 5, 4, 20, 15);
        (void)store.evaluate(evening);

        AllocCounterScope steady;
        for (int i = 0; i < 100; ++i) {
            const uint32_t c = store.addInhibition(true);
            const NightLightEvalResult eval1 = store.evaluate(evening);
            const NightLightFadeResult fade = store.stepFade(500);
            const bool removed = store.removeInhibition(c);
            const NightLightEvalResult eval2 = store.evaluate(evening);
            const WhitePoint wp = whitePoint(3500 + (i % 40) * 50);
            const bool wrote = writeGammaTable(wp, 256, ramp);
            if (c == 0u || !removed || !wrote || eval1.nextWakeMs <= 0 || eval2.nextWakeMs <= 0
                || fade.backendActive != store.shouldHoldBackend()) {
                steady.finish();
                QFAIL("Steady-state operation invariant failed");
            }
        }
        steady.finish();
        QCOMPARE(steady.count, uint64_t(0));
#endif
    }

    void reentrantDestructionDuringSignalIsSafe()
    {
        // Destroy on currentTemperatureChanged.
        {
            QDateTime now = utc(2026, 5, 4, 22, 0);
            auto backend = std::make_unique<ReentrantTestBackend>();
            auto light = std::make_unique<NightLight>(std::move(backend), [&now]() {
                return now;
            });
            light->setFadeDuration(0);
            light->setMode(NightLight::Mode::Constant);

            bool destroyed = false;
            QObject::connect(light.get(), &NightLight::currentTemperatureChanged, this, [&]() {
                destroyed = true;
                light.reset();
            });
            light->setEnabled(true);
            QVERIFY(destroyed);
            QVERIFY(!light);
        }

        // Destroy on an earlier derived signal (activeChanged).
        {
            QDateTime now = utc(2026, 5, 4, 22, 0);
            auto backend = std::make_unique<ReentrantTestBackend>();
            auto light = std::make_unique<NightLight>(std::move(backend), [&now]() {
                return now;
            });
            light->setFadeDuration(0);
            light->setMode(NightLight::Mode::Constant);

            bool destroyed = false;
            QObject::connect(light.get(), &NightLight::activeChanged, this, [&]() {
                destroyed = true;
                light.reset();
            });
            light->setEnabled(true);
            QVERIFY(destroyed);
            QVERIFY(!light);
        }
    }

    void generationWraparoundAndTableExhaustion()
    {
        // Wrap a single slot's 16-bit generation from 65,535 back to 1 (skipping 0).
        {
            NightLightStore store;
            uint32_t lastCookie = 0u;
            for (uint32_t i = 0; i < 65536u; ++i) {
                const uint32_t cookie = store.addInhibition(false);
                QVERIFY(cookie != 0u);
                QCOMPARE(cookie & 0xFFFFu, 0u);
                QVERIFY((cookie >> 16) != 0u);
                if (i == 65534u) {
                    QCOMPARE(cookie >> 16, 65535u);
                } else if (i == 65535u) {
                    QCOMPARE(cookie >> 16, 1u);
                }
                lastCookie = cookie;
                QVERIFY(store.removeInhibition(cookie));
            }
            QVERIFY(!store.hasInhibition(lastCookie));
            QCOMPARE(store.inhibitionCount(), 0u);
        }

        // Fill all 65,535 live slots and verify exhaustion returns 0, then recovers on removal.
        {
            NightLightStore store;
            std::vector<uint32_t> cookies;
            cookies.reserve(NightLightLimits::MaximumInhibitions);
            for (uint32_t i = 0; i < NightLightLimits::MaximumInhibitions; ++i) {
                const uint32_t cookie = store.addInhibition(false);
                QVERIFY(cookie != 0u);
                cookies.push_back(cookie);
            }
            QCOMPARE(store.inhibitionCount(), NightLightLimits::MaximumInhibitions);
            QCOMPARE(store.addInhibition(false), 0u);

            const uint32_t freed = cookies.back();
            cookies.pop_back();
            QVERIFY(store.removeInhibition(freed));
            const uint32_t reused = store.addInhibition(false);
            QVERIFY(reused != 0u);
            QVERIFY(reused != freed);
            QCOMPARE(reused & 0xFFFFu, freed & 0xFFFFu);
            cookies.push_back(reused);

            for (uint32_t c : cookies) {
                QVERIFY(store.removeInhibition(c));
            }
            QCOMPARE(store.inhibitionCount(), 0u);
        }
    }

    void invalidInputsAndEdgeGuards()
    {
        // Invalid QDateTime must evaluate safely without crashing.
        {
            NightLightStore store;
            (void)store.setAvailable(true);
            (void)store.setEnabled(true);
            (void)store.setMode(ScheduleMode::Hours);
            const NightLightEvalResult hoursResult = store.evaluate(QDateTime{});
            QVERIFY(hoursResult.nextWakeMs > 0);
            QVERIFY(!store.hot().active());

            QVERIFY(store.setLocation(51.5074, -0.1278));
            (void)store.setMode(ScheduleMode::Location);
            const NightLightEvalResult locResult = store.evaluate(QDateTime{});
            QVERIFY(locResult.nextWakeMs > 0);
            QVERIFY(!store.hot().active());
        }

        // stepFade() when not fading is a no-op and requests stopping the timer.
        {
            NightLightStore store;
            const int before = store.hot().currentTemperature;
            const NightLightFadeResult res = store.stepFade(500);
            QCOMPARE(res.changes, NightLightChangeMask(NightLightChangeNone));
            QVERIFY(res.stopFadeTimer);
            QCOMPARE(store.hot().currentTemperature, before);
        }

        // setFadeDuration(0) while fading followed by evaluate() snaps immediately.
        {
            NightLightStore store;
            (void)store.setAvailable(true);
            (void)store.setMode(ScheduleMode::Constant);
            (void)store.setFadeDuration(1000);
            (void)store.setEnabled(true);
            const NightLightEvalResult startFade = store.evaluate(utc(2026, 5, 4, 22, 0));
            QCOMPARE(startFade.fadeAction, FadeTimerAction::Start);
            QVERIFY(store.hot().fading());
            QCOMPARE(store.hot().currentTemperature, ColorTemperature::Neutral);

            QVERIFY(store.setFadeDuration(0));
            const NightLightEvalResult snapped = store.evaluate(utc(2026, 5, 4, 22, 0));
            QCOMPARE(snapped.fadeAction, FadeTimerAction::Stop);
            QVERIFY(!store.hot().fading());
            QCOMPARE(store.hot().currentTemperature, store.hot().targetTemperature);
            QVERIFY((snapped.changes & NightLightChangeCurrent) != 0u);
        }

        // writeGammaTable clamps NaN channels to 0 without UB, and gammaTable rejects size < 2.
        {
            std::array<quint16, 12> buf{};
            const double nan = std::numeric_limits<double>::quiet_NaN();
            QVERIFY(writeGammaTable(WhitePoint{nan, 1.0, 0.5}, 4, buf));
            for (std::size_t i = 0; i < 4; ++i) {
                QCOMPARE(buf[i], quint16(0));
            }
            QCOMPARE(buf[7], quint16(65535));
            QCOMPARE(buf[11], quint16(32768));

            QVERIFY(writeGammaTable(WhitePoint{1.0, nan, 1.0}, 4, buf));
            for (std::size_t i = 4; i < 8; ++i) {
                QCOMPARE(buf[i], quint16(0));
            }

            QVERIFY(writeGammaTable(WhitePoint{1.0, 1.0, nan}, 4, buf));
            for (std::size_t i = 8; i < 12; ++i) {
                QCOMPARE(buf[i], quint16(0));
            }

            QVERIFY(gammaTable(WhitePoint{}, 0u).isEmpty());
            QVERIFY(gammaTable(WhitePoint{}, 1u).isEmpty());
        }
    }

    void backendAvailableChangedDestroysNightLightSafely()
    {
        // Trigger destruction inside backend->setWhitePoint().
        {
            QDateTime now = utc(2026, 5, 4, 22, 0);
            auto backend = std::make_unique<ReentrantTestBackend>();
            ReentrantTestBackend* rawBackend = backend.get();
            auto light = std::make_unique<NightLight>(std::move(backend), [&now]() {
                return now;
            });
            light->setFadeDuration(0);
            light->setMode(NightLight::Mode::Constant);

            bool destroyed = false;
            rawBackend->onSetWhitePoint = [rawBackend](const WhitePoint&) {
                rawBackend->setAvailable(false);
            };
            QObject::connect(light.get(), &NightLight::availableChanged, this, [&]() {
                destroyed = true;
                light.reset();
            });
            light->setEnabled(true);
            QVERIFY(destroyed);
            QVERIFY(!light);
        }

        // Trigger destruction inside backend->setActive().
        {
            QDateTime now = utc(2026, 5, 4, 22, 0);
            auto backend = std::make_unique<ReentrantTestBackend>();
            ReentrantTestBackend* rawBackend = backend.get();
            auto light = std::make_unique<NightLight>(std::move(backend), [&now]() {
                return now;
            });
            light->setFadeDuration(1000);
            light->setMode(NightLight::Mode::Constant);

            bool destroyed = false;
            rawBackend->onSetActive = [rawBackend](bool active) {
                if (active) {
                    rawBackend->setAvailable(false);
                }
            };
            QObject::connect(light.get(), &NightLight::availableChanged, this, [&]() {
                destroyed = true;
                light.reset();
            });
            light->setEnabled(true);
            QVERIFY(destroyed);
            QVERIFY(!light);
        }
    }

    void reentrantSetterInSignalCoalescesWithoutDuplicateNotifications()
    {
        // Reentrant setEnabled(false) inside currentTemperatureChanged emits each transition once.
        {
            QDateTime now = utc(2026, 5, 4, 22, 0);
            auto backend = std::make_unique<ReentrantTestBackend>();
            NightLight light(std::move(backend), [&now]() {
                return now;
            });
            light.setFadeDuration(0);
            light.setMode(NightLight::Mode::Constant);

            QSignalSpy enabledSpy(&light, &NightLight::enabledChanged);
            QSignalSpy activeSpy(&light, &NightLight::activeChanged);
            QSignalSpy targetSpy(&light, &NightLight::targetTemperatureChanged);
            QSignalSpy currentSpy(&light, &NightLight::currentTemperatureChanged);

            bool tripped = false;
            QObject::connect(&light, &NightLight::currentTemperatureChanged, this, [&]() {
                if (!tripped) {
                    tripped = true;
                    light.setEnabled(false);
                }
            });

            light.setEnabled(true);
            QVERIFY(tripped);
            QVERIFY(!light.isEnabled());
            QVERIFY(!light.isActive());
            QCOMPARE(light.targetTemperature(), ColorTemperature::Neutral);
            QCOMPARE(light.currentTemperature(), ColorTemperature::Neutral);
            QCOMPARE(enabledSpy.count(), 2);
            QCOMPARE(activeSpy.count(), 2);
            QCOMPARE(targetSpy.count(), 2);
            QCOMPARE(currentSpy.count(), 2);
        }

        // Reentrant setNightTemperature(3000) inside activeChanged coalesces target/current to one emit.
        {
            QDateTime now = utc(2026, 5, 4, 22, 0);
            auto backend = std::make_unique<ReentrantTestBackend>();
            NightLight light(std::move(backend), [&now]() {
                return now;
            });
            light.setFadeDuration(0);
            light.setMode(NightLight::Mode::Constant);

            QSignalSpy activeSpy(&light, &NightLight::activeChanged);
            QSignalSpy targetSpy(&light, &NightLight::targetTemperatureChanged);
            QSignalSpy currentSpy(&light, &NightLight::currentTemperatureChanged);

            QObject::connect(&light, &NightLight::activeChanged, this, [&]() {
                light.setNightTemperature(3000);
            });

            light.setEnabled(true);
            QVERIFY(light.isActive());
            QCOMPARE(light.targetTemperature(), 3000);
            QCOMPARE(light.currentTemperature(), 3000);
            QCOMPARE(activeSpy.count(), 1);
            QCOMPARE(targetSpy.count(), 1);
            QCOMPARE(currentSpy.count(), 1);
        }
    }

    void derivedPropertiesAreConsistentInPrimarySignals()
    {
        QDateTime now = utc(2026, 5, 4, 22, 0);
        auto backend = std::make_unique<ReentrantTestBackend>();
        ReentrantTestBackend* rawBackend = backend.get();
        NightLight light(std::move(backend), [&now]() {
            return now;
        });
        light.setFadeDuration(0);

        bool checkedEnabled = false;
        bool activeOnEnabled = false;
        int targetOnEnabled = 0;
        int currentOnEnabled = 0;
        QObject::connect(&light, &NightLight::enabledChanged, this, [&]() {
            if (light.isEnabled()) {
                checkedEnabled = true;
                activeOnEnabled = light.isActive();
                targetOnEnabled = light.targetTemperature();
                currentOnEnabled = light.currentTemperature();
            }
        });
        light.setEnabled(true);
        QVERIFY(checkedEnabled);
        QVERIFY(activeOnEnabled);
        QCOMPARE(targetOnEnabled, NightLight::DefaultNightTemperature);
        QCOMPARE(currentOnEnabled, NightLight::DefaultNightTemperature);

        bool checkedAvailable = false;
        bool activeMatchedAvailable = false;
        QObject::connect(&light, &NightLight::availableChanged, this, [&]() {
            checkedAvailable = true;
            activeMatchedAvailable = (light.isActive() == light.isAvailable());
        });
        rawBackend->setAvailable(false);
        QVERIFY(checkedAvailable);
        QVERIFY(activeMatchedAvailable);
        rawBackend->setAvailable(true);

        bool checkedMode = false;
        bool nextValidOnConstant = true;
        QObject::connect(&light, &NightLight::modeChanged, this, [&]() {
            if (light.mode() == NightLight::Mode::Constant) {
                checkedMode = true;
                nextValidOnConstant = light.nextTransition().isValid();
            }
        });
        light.setMode(NightLight::Mode::Constant);
        QVERIFY(checkedMode);
        QVERIFY(!nextValidOnConstant);

        light.setMode(NightLight::Mode::Hours);
        bool checkedHours = false;
        QDateTime nextOnHours;
        QObject::connect(&light, &NightLight::hoursChanged, this, [&]() {
            checkedHours = true;
            nextOnHours = light.nextTransition();
            // Nested non-schedule setter inside hoursChanged must preserve the schedule update.
            light.setNightTemperature(3200);
        });
        QVERIFY(light.setHours(QTime(21, 0), QTime(7, 0)));
        QVERIFY(checkedHours);
        QCOMPARE(nextOnHours, utc(2026, 5, 5, 7, 0));
        QCOMPARE(light.nextTransition(), utc(2026, 5, 5, 7, 0));
        QCOMPARE(light.currentTemperature(), 3200);
    }

    void overdueTemporaryInhibitionExpiresBeforeNewInhibit()
    {
        QDateTime now = utc(2026, 5, 4, 23, 0);
        auto backend = std::make_unique<ReentrantTestBackend>();
        NightLight light(std::move(backend), [&now]() {
            return now;
        });
        light.setFadeDuration(0);
        light.setMode(NightLight::Mode::Hours);
        QVERIFY(light.setHours(QTime(20, 0), QTime(6, 0)));
        light.setEnabled(true);

        const uint c1 = light.inhibit(true);
        QVERIFY(c1 != 0u);
        QVERIFY(light.isInhibited());
        QVERIFY(light.store().hasInhibition(c1));

        // Advance past the 06:00 transition without refreshing, then pause again.
        now = utc(2026, 5, 5, 6, 5);
        const uint c2 = light.inhibit(true);
        QVERIFY(c2 != 0u);
        QVERIFY(light.isInhibited());
        QVERIFY(!light.store().hasInhibition(c1));
        QVERIFY(light.store().hasInhibition(c2));
        QCOMPARE(light.store().cold().resumeAt, utc(2026, 5, 5, 20, 0));
    }
};

QTEST_GUILESS_MAIN(TestNightLightStore)
#include "test_nightlightstore.moc"
