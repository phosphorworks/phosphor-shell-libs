// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "schedule.h"

#include "solarposition.h"

#include <QTimeZone>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <numbers>

namespace PhosphorServiceNightLight::Schedule {

namespace {

constexpr int kSecondsPerDay = 24 * 60 * 60;

// The location search: coarse steps, then bisection down to a second. A
// twilight lasts at least about twenty minutes (at the equator), so a
// two-minute step cannot step over one.
constexpr qint64 kSearchStepSeconds = 2 * 60;
constexpr qint64 kSearchHorizonSeconds = 2 * kSecondsPerDay;

enum class Light : uint8_t {
    Day,
    Twilight,
    Night,
};

constexpr Light classify(double night) noexcept
{
    if (night <= 0.0) {
        return Light::Day;
    }
    if (night >= 1.0) {
        return Light::Night;
    }
    return Light::Twilight;
}

Light lightAtMsecs(const SolarObserver& observer, qint64 utcMsecs) noexcept
{
    static const double kSinDayElevation = std::sin(DayElevation * std::numbers::pi / 180.0);
    static const double kSinNightElevation = std::sin(NightElevation * std::numbers::pi / 180.0);
    const double sine = solarElevationSineAtUtcMsecs(observer, utcMsecs);
    if (sine >= kSinDayElevation) {
        return Light::Day;
    }
    if (sine <= kSinNightElevation) {
        return Light::Night;
    }
    return Light::Twilight;
}

// Offset in seconds after @p fromMsecs where light stops being @p light, or -1
// when @p light holds across the entire search horizon.
qint64 nextChangeOffsetSeconds(const SolarObserver& observer, qint64 fromMsecs, Light light) noexcept
{
    for (qint64 offset = kSearchStepSeconds; offset <= kSearchHorizonSeconds; offset += kSearchStepSeconds) {
        if (lightAtMsecs(observer, fromMsecs + offset * 1000) == light) {
            continue;
        }
        qint64 low = offset - kSearchStepSeconds;
        qint64 high = offset;
        while (high - low > 1) {
            const qint64 middle = low + (high - low) / 2;
            if (lightAtMsecs(observer, fromMsecs + middle * 1000) == light) {
                low = middle;
            } else {
                high = middle;
            }
        }
        return high;
    }
    return -1;
}

} // namespace

int effectiveTransitionSeconds(QTime eveningStart, QTime morningStart, int requested)
{
    if (!eveningStart.isValid() || !morningStart.isValid() || eveningStart == morningStart) {
        return 0;
    }
    const int night = (eveningStart.secsTo(morningStart) + kSecondsPerDay) % kSecondsPerDay;
    const int day = kSecondsPerDay - night;
    return std::clamp(requested, 0, std::min(night, day) / 2);
}

Phase evaluateHours(const Hours& hours, const QDateTime& now)
{
    if (!now.isValid() || !hours.eveningStart.isValid() || !hours.morningStart.isValid()
        || hours.eveningStart == hours.morningStart) {
        return {};
    }
    const int duration = effectiveTransitionSeconds(hours.eveningStart, hours.morningStart, hours.transitionSeconds);

    struct Event
    {
        QDateTime start;
        bool toNight = false;
    };
    // Yesterday through the day after tomorrow: always one event at or before
    // now and one after it, however the times and the transitions fall.
    std::array<Event, 8> events;
    const auto zone = now.timeRepresentation();
    const QDate baseDate = now.date();
    std::size_t idx = 0;
    for (int day = -1; day <= 2; ++day) {
        const QDate date = baseDate.addDays(day);
        events[idx++] = Event{QDateTime(date, hours.eveningStart, zone), true};
        events[idx++] = Event{QDateTime(date, hours.morningStart, zone), false};
    }
    std::sort(events.begin(), events.end(), [](const Event& a, const Event& b) {
        return a.start < b.start;
    });
    const auto after =
        std::upper_bound(events.cbegin(), events.cend(), now, [](const QDateTime& moment, const Event& e) {
            return moment < e.start;
        });
    const Event& current = *std::prev(after);

    Phase phase;
    phase.nextTransition = after->start;
    const QDateTime end = current.start.addSecs(duration);
    if (now < end) {
        const double progress = double(current.start.msecsTo(now)) / (double(duration) * 1000.0);
        phase.night = current.toNight ? progress : 1.0 - progress;
        phase.transitioning = true;
        phase.transitionEnd = end;
    } else {
        phase.night = current.toNight ? 1.0 : 0.0;
    }
    return phase;
}

double nightForElevation(double elevation)
{
    return std::clamp((DayElevation - elevation) / (DayElevation - NightElevation), 0.0, 1.0);
}

Phase evaluateLocation(double latitude, double longitude, const QDateTime& now)
{
    if (!now.isValid()) {
        return {};
    }
    Phase phase;
    const SolarObserver observer = makeSolarObserver(latitude, longitude);
    const qint64 nowMsecs = now.toMSecsSinceEpoch();
    phase.night = nightForElevation(solarElevationAtUtcMsecs(observer, nowMsecs));
    Light light = classify(phase.night);
    qint64 fromMsecs = nowMsecs;
    QDateTime from = now;
    if (light == Light::Twilight) {
        phase.transitioning = true;
        const qint64 endOffset = nextChangeOffsetSeconds(observer, nowMsecs, Light::Twilight);
        if (endOffset < 0) {
            return phase;
        }
        fromMsecs = nowMsecs + endOffset * 1000;
        from = now.addSecs(endOffset);
        phase.transitionEnd = from;
        light = lightAtMsecs(observer, fromMsecs);
    }
    const qint64 nextOffset = nextChangeOffsetSeconds(observer, fromMsecs, light);
    if (nextOffset >= 0) {
        phase.nextTransition = from.addSecs(nextOffset);
    }
    return phase;
}

int fadeTemperature(int from, int to, double progress)
{
    const double t = std::clamp(progress, 0.0, 1.0);
    const double eased = t * t * (3.0 - 2.0 * t);
    return int(std::lround(from + (to - from) * eased));
}

int mixTemperature(int day, int nightTemperature, double night)
{
    const double t = std::clamp(night, 0.0, 1.0);
    return int(std::lround(day + (nightTemperature - day) * t));
}

} // namespace PhosphorServiceNightLight::Schedule
