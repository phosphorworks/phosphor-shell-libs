// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceNightLight/ColorTemperature.h>
#include <PhosphorServiceNightLight/phosphorservicenightlight_export.h>

#include <QDateTime>
#include <QTime>
#include <QtGlobal>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace PhosphorServiceNightLight {

/// Tagged schedule mode used by `NightLightStore`.
enum class ScheduleMode : uint8_t {
    Constant = 0,
    Hours = 1,
    Location = 2,
};

/// Packed hot flags for `NightLightHot`.
enum NightLightFlag : uint8_t {
    NightLightFlagNone = 0u,
    NightLightFlagAvailable = 1u << 0,
    NightLightFlagEnabled = 1u << 1,
    NightLightFlagHasLocation = 1u << 2,
    NightLightFlagInhibited = 1u << 3,
    NightLightFlagActive = 1u << 4,
    NightLightFlagFading = 1u << 5,
    NightLightFlagTransitioning = 1u << 6,
};

/// Narrow change mask returned by `NightLightStore` state evaluation and fade steps.
enum NightLightChangeFlag : uint16_t {
    NightLightChangeNone = 0u,
    NightLightChangeInhibited = 1u << 0,
    NightLightChangeTarget = 1u << 1,
    NightLightChangeCurrent = 1u << 2,
    NightLightChangeActive = 1u << 3,
    NightLightChangeNextTransition = 1u << 4,
};

using NightLightChangeMask = uint16_t;

/// Action requested for the fade timer after an evaluation pass.
enum class FadeTimerAction : uint8_t {
    Keep = 0,
    Start = 1,
    Stop = 2,
};

/// Default and limit constants shared between `NightLightStore` and `NightLight`.
namespace NightLightLimits {
inline constexpr int DefaultTransitionDuration = 30 * 60;
inline constexpr int MaximumTransitionDuration = 6 * 60 * 60;
inline constexpr int DefaultFadeDuration = 1000;
inline constexpr int MaximumFadeDuration = 10000;
inline constexpr int DefaultNightTemperature = 4500;
inline constexpr uint32_t MaximumInhibitions = 0xFFFFu;
} // namespace NightLightLimits

/// Contiguous hot state for `NightLightStore`.
struct NightLightHot
{
    int dayTemperature = ColorTemperature::Neutral;
    int nightTemperature = NightLightLimits::DefaultNightTemperature;
    int transitionDuration = NightLightLimits::DefaultTransitionDuration;
    int fadeDuration = NightLightLimits::DefaultFadeDuration;
    int targetTemperature = ColorTemperature::Neutral;
    int currentTemperature = ColorTemperature::Neutral;
    int fadeFrom = ColorTemperature::Neutral;
    ScheduleMode mode = ScheduleMode::Hours;
    uint8_t flags = NightLightFlagNone;
    uint16_t reserved = 0;

    [[nodiscard]] constexpr bool available() const noexcept
    {
        return (flags & NightLightFlagAvailable) != 0;
    }
    [[nodiscard]] constexpr bool enabled() const noexcept
    {
        return (flags & NightLightFlagEnabled) != 0;
    }
    [[nodiscard]] constexpr bool hasLocation() const noexcept
    {
        return (flags & NightLightFlagHasLocation) != 0;
    }
    [[nodiscard]] constexpr bool inhibited() const noexcept
    {
        return (flags & NightLightFlagInhibited) != 0;
    }
    [[nodiscard]] constexpr bool active() const noexcept
    {
        return (flags & NightLightFlagActive) != 0;
    }
    [[nodiscard]] constexpr bool fading() const noexcept
    {
        return (flags & NightLightFlagFading) != 0;
    }
    [[nodiscard]] constexpr bool transitioning() const noexcept
    {
        return (flags & NightLightFlagTransitioning) != 0;
    }
};

static_assert(sizeof(NightLightHot) == 32);

/// Cold schedule times, coordinates, and timestamps for `NightLightStore`.
struct NightLightCold
{
    QTime eveningStart{18, 0};
    QTime morningStart{6, 0};
    double latitude = 0.0;
    double longitude = 0.0;
    QDateTime resumeAt;
    QDateTime nextTransition;
    QDateTime transitionEnd;
};

/// Result of one `NightLightStore::evaluate()` pass.
struct NightLightEvalResult
{
    NightLightChangeMask changes = NightLightChangeNone;
    FadeTimerAction fadeAction = FadeTimerAction::Keep;
    bool backendActive = false;
    qint64 nextWakeMs = 60 * 1000;
};

/// Result of one `NightLightStore::stepFade()` tick.
struct NightLightFadeResult
{
    NightLightChangeMask changes = NightLightChangeNone;
    bool stopFadeTimer = false;
    bool backendActive = false;
};

/// QObject-free, Wayland-free state machine and generational inhibition table
/// for night-light scheduling, fading, and availability tracking.
class PHOSPHORSERVICENIGHTLIGHT_EXPORT NightLightStore
{
public:
    static constexpr int kDefaultTransitionDuration = NightLightLimits::DefaultTransitionDuration;
    static constexpr int kMaximumTransitionDuration = NightLightLimits::MaximumTransitionDuration;
    static constexpr int kDefaultFadeDuration = NightLightLimits::DefaultFadeDuration;
    static constexpr int kMaximumFadeDuration = NightLightLimits::MaximumFadeDuration;
    static constexpr int kDefaultNightTemperature = NightLightLimits::DefaultNightTemperature;
    static constexpr uint32_t kMaximumInhibitions = NightLightLimits::MaximumInhibitions;
    static constexpr int kSnapKelvin = 50;
    static constexpr qint64 kTransitionStepMs = 2000;
    static constexpr qint64 kMaximumWaitMs = 60 * 1000;

    NightLightStore() = default;
    NightLightStore(const NightLightStore&) = delete;
    NightLightStore& operator=(const NightLightStore&) = delete;
    NightLightStore(NightLightStore&&) = delete;
    NightLightStore& operator=(NightLightStore&&) = delete;

    [[nodiscard]] const NightLightHot& hot() const noexcept
    {
        return m_hot;
    }

    [[nodiscard]] const NightLightCold& cold() const noexcept
    {
        return m_cold;
    }

    [[nodiscard]] uint32_t inhibitionCount() const noexcept
    {
        return m_liveInhibitions;
    }

    [[nodiscard]] uint32_t temporaryInhibitionCount() const noexcept
    {
        return m_temporaryInhibitions;
    }

    /// Return whether the backend should hold gamma control for the current state.
    [[nodiscard]] bool shouldHoldBackend() const noexcept
    {
        return m_hot.enabled() || m_hot.currentTemperature != ColorTemperature::Neutral;
    }

    /// Update backend availability. Returns true if the value changed.
    [[nodiscard]] bool setAvailable(bool available) noexcept;

    /// Update user enabled state. Returns true if the value changed.
    [[nodiscard]] bool setEnabled(bool enabled) noexcept;

    /// Update schedule mode. Returns true if the value changed.
    [[nodiscard]] bool setMode(ScheduleMode mode) noexcept;

    /// Update day temperature (clamped). Returns true if the value changed.
    [[nodiscard]] bool setDayTemperature(int kelvin) noexcept;

    /// Update night temperature (clamped). Returns true if the value changed.
    [[nodiscard]] bool setNightTemperature(int kelvin) noexcept;

    /// Validate and update fixed-hours schedule. Writes `*outChanged` when valid.
    [[nodiscard]] bool setHours(QTime eveningStart, QTime morningStart, bool* outChanged = nullptr);

    /// Update transition duration in seconds (clamped). Returns true if changed.
    [[nodiscard]] bool setTransitionDuration(int seconds) noexcept;

    /// Validate and update geographic location. Writes `*outChanged` when valid.
    [[nodiscard]] bool setLocation(double latitude, double longitude, bool* outChanged = nullptr) noexcept;

    /// Forget geographic location. Returns true if a location was set.
    [[nodiscard]] bool clearLocation() noexcept;

    /// Update fade duration in milliseconds (clamped). Returns true if changed.
    [[nodiscard]] bool setFadeDuration(int milliseconds) noexcept;

    /// Expire overdue temporary inhibitions against `now` without evaluating the schedule.
    void expireTemporaryInhibitions(const QDateTime& now) noexcept;

    /// Register a new inhibition and return a non-zero generational cookie.
    /// Returns 0 only when all 65,535 live slots are occupied.
    [[nodiscard]] uint32_t addInhibition(bool untilNextTransition);

    /// Release an inhibition by generational cookie. Returns true if it was active.
    [[nodiscard]] bool removeInhibition(uint32_t cookie) noexcept;

    /// Return true if `cookie` names a currently live inhibition slot.
    [[nodiscard]] bool hasInhibition(uint32_t cookie) const noexcept;

    /// Evaluate the schedule and inhibitions at `now`, returning state deltas and timer actions.
    [[nodiscard]] NightLightEvalResult evaluate(const QDateTime& now, bool scheduleChanged = false);

    /// Advance an active fade using `elapsedMs` since fade start.
    [[nodiscard]] NightLightFadeResult stepFade(qint64 elapsedMs) noexcept;

private:
    static constexpr uint8_t kInhibitLive = 1u << 0;
    static constexpr uint8_t kInhibitTemporary = 1u << 1;

    void clearExpiredTemporaryInhibitions() noexcept;

    NightLightHot m_hot;
    NightLightCold m_cold;

    // Flat generational slot map for active inhibitions.
    std::vector<uint16_t> m_inhibitGenerations;
    std::vector<uint8_t> m_inhibitFlags;
    std::vector<uint16_t> m_inhibitFreeList;
    uint32_t m_liveInhibitions = 0;
    uint32_t m_temporaryInhibitions = 0;
    bool m_needsResumeTimestamp = false;
    bool m_scheduleDirty = false;
};

} // namespace PhosphorServiceNightLight
