// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNightLight/NightLightStore.h>

#include "schedule.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace PhosphorServiceNightLight {

namespace {

void setFlag(uint8_t& flags, uint8_t bit, bool value) noexcept
{
    if (value) {
        flags |= bit;
    } else {
        flags &= static_cast<uint8_t>(~bit);
    }
}

uint32_t packCookie(uint16_t slotIndex, uint16_t generation) noexcept
{
    return (static_cast<uint32_t>(generation) << 16) | static_cast<uint32_t>(slotIndex);
}

Schedule::Phase evaluatePhase(const NightLightHot& hot, const NightLightCold& cold, const QDateTime& now)
{
    switch (hot.mode) {
    case ScheduleMode::Constant: {
        Schedule::Phase always;
        always.night = 1.0;
        return always;
    }
    case ScheduleMode::Hours:
        return Schedule::evaluateHours({cold.eveningStart, cold.morningStart, hot.transitionDuration}, now);
    case ScheduleMode::Location:
        return hot.hasLocation() ? Schedule::evaluateLocation(cold.latitude, cold.longitude, now) : Schedule::Phase{};
    }
    return {};
}

} // namespace

bool NightLightStore::setAvailable(bool available) noexcept
{
    if (m_hot.available() == available) {
        return false;
    }
    setFlag(m_hot.flags, NightLightFlagAvailable, available);
    return true;
}

bool NightLightStore::setEnabled(bool enabled) noexcept
{
    if (m_hot.enabled() == enabled) {
        return false;
    }
    setFlag(m_hot.flags, NightLightFlagEnabled, enabled);
    return true;
}

bool NightLightStore::setMode(ScheduleMode mode) noexcept
{
    if (m_hot.mode == mode) {
        return false;
    }
    m_hot.mode = mode;
    m_scheduleDirty = true;
    return true;
}

bool NightLightStore::setDayTemperature(int kelvin) noexcept
{
    kelvin = ColorTemperature::bound(kelvin);
    if (m_hot.dayTemperature == kelvin) {
        return false;
    }
    m_hot.dayTemperature = kelvin;
    return true;
}

bool NightLightStore::setNightTemperature(int kelvin) noexcept
{
    kelvin = ColorTemperature::bound(kelvin);
    if (m_hot.nightTemperature == kelvin) {
        return false;
    }
    m_hot.nightTemperature = kelvin;
    return true;
}

bool NightLightStore::setHours(QTime eveningStart, QTime morningStart, bool* outChanged)
{
    if (outChanged) {
        *outChanged = false;
    }
    if (!eveningStart.isValid() || !morningStart.isValid()) {
        return false;
    }
    const QTime evening(eveningStart.hour(), eveningStart.minute());
    const QTime morning(morningStart.hour(), morningStart.minute());
    if (evening == morning) {
        return false;
    }
    if (evening == m_cold.eveningStart && morning == m_cold.morningStart) {
        return true;
    }
    m_cold.eveningStart = evening;
    m_cold.morningStart = morning;
    m_scheduleDirty = true;
    if (outChanged) {
        *outChanged = true;
    }
    return true;
}

bool NightLightStore::setTransitionDuration(int seconds) noexcept
{
    seconds = std::clamp(seconds, 0, kMaximumTransitionDuration);
    if (m_hot.transitionDuration == seconds) {
        return false;
    }
    m_hot.transitionDuration = seconds;
    m_scheduleDirty = true;
    return true;
}

bool NightLightStore::setLocation(double latitude, double longitude, bool* outChanged) noexcept
{
    if (outChanged) {
        *outChanged = false;
    }
    if (!std::isfinite(latitude) || !std::isfinite(longitude) || latitude < -90.0 || latitude > 90.0
        || longitude < -180.0 || longitude > 180.0) {
        return false;
    }
    if (m_hot.hasLocation() && latitude == m_cold.latitude && longitude == m_cold.longitude) {
        return true;
    }
    setFlag(m_hot.flags, NightLightFlagHasLocation, true);
    m_cold.latitude = latitude;
    m_cold.longitude = longitude;
    m_scheduleDirty = true;
    if (outChanged) {
        *outChanged = true;
    }
    return true;
}

bool NightLightStore::clearLocation() noexcept
{
    if (!m_hot.hasLocation()) {
        return false;
    }
    setFlag(m_hot.flags, NightLightFlagHasLocation, false);
    m_cold.latitude = 0.0;
    m_cold.longitude = 0.0;
    m_scheduleDirty = true;
    return true;
}

bool NightLightStore::setFadeDuration(int milliseconds) noexcept
{
    milliseconds = std::clamp(milliseconds, 0, kMaximumFadeDuration);
    if (m_hot.fadeDuration == milliseconds) {
        return false;
    }
    m_hot.fadeDuration = milliseconds;
    return true;
}

void NightLightStore::expireTemporaryInhibitions(const QDateTime& now) noexcept
{
    if (m_temporaryInhibitions > 0u && !m_needsResumeTimestamp && !m_scheduleDirty && m_cold.resumeAt.isValid()
        && now.isValid() && now >= m_cold.resumeAt) {
        clearExpiredTemporaryInhibitions();
    }
}

uint32_t NightLightStore::addInhibition(bool untilNextTransition)
{
    uint16_t slotIndex = 0;
    if (!m_inhibitFreeList.empty()) {
        slotIndex = m_inhibitFreeList.back();
        m_inhibitFreeList.pop_back();
    } else {
        if (m_inhibitGenerations.size() >= kMaximumInhibitions) {
            return 0u;
        }
        const std::size_t newSize = m_inhibitGenerations.size() + 1;
        // Pre-reserve all three vectors before mutating any of them so slot
        // arrays remain length-matched and removeInhibition() never allocates.
        if (newSize > m_inhibitGenerations.capacity()) {
            const std::size_t grown = std::min<std::size_t>(
                kMaximumInhibitions, std::max<std::size_t>(newSize, m_inhibitGenerations.capacity() * 2));
            m_inhibitGenerations.reserve(grown);
            m_inhibitFlags.reserve(grown);
            m_inhibitFreeList.reserve(grown);
        } else {
            if (m_inhibitFlags.capacity() < newSize) {
                m_inhibitFlags.reserve(m_inhibitGenerations.capacity());
            }
            if (m_inhibitFreeList.capacity() < newSize) {
                m_inhibitFreeList.reserve(m_inhibitGenerations.capacity());
            }
        }
        slotIndex = static_cast<uint16_t>(m_inhibitGenerations.size());
        m_inhibitGenerations.push_back(1u);
        m_inhibitFlags.push_back(0u);
    }

    uint8_t flags = kInhibitLive;
    if (untilNextTransition) {
        flags |= kInhibitTemporary;
        if (m_temporaryInhibitions == 0u) {
            m_needsResumeTimestamp = true;
        }
        ++m_temporaryInhibitions;
    }
    m_inhibitFlags[slotIndex] = flags;
    ++m_liveInhibitions;
    return packCookie(slotIndex, m_inhibitGenerations[slotIndex]);
}

bool NightLightStore::removeInhibition(uint32_t cookie) noexcept
{
    const uint16_t generation = static_cast<uint16_t>(cookie >> 16);
    const uint16_t slotIndex = static_cast<uint16_t>(cookie & 0xFFFFu);
    if (generation == 0u || slotIndex >= m_inhibitGenerations.size()) {
        return false;
    }
    if (m_inhibitGenerations[slotIndex] != generation || (m_inhibitFlags[slotIndex] & kInhibitLive) == 0u) {
        return false;
    }

    const bool wasTemporary = (m_inhibitFlags[slotIndex] & kInhibitTemporary) != 0u;
    m_inhibitFlags[slotIndex] = 0u;
    uint16_t nextGen = static_cast<uint16_t>(generation + 1u);
    if (nextGen == 0u) {
        nextGen = 1u;
    }
    m_inhibitGenerations[slotIndex] = nextGen;
    m_inhibitFreeList.push_back(slotIndex);

    --m_liveInhibitions;
    if (wasTemporary) {
        --m_temporaryInhibitions;
        if (m_temporaryInhibitions == 0u) {
            m_cold.resumeAt = {};
            m_needsResumeTimestamp = false;
        }
    }
    return true;
}

bool NightLightStore::hasInhibition(uint32_t cookie) const noexcept
{
    const uint16_t generation = static_cast<uint16_t>(cookie >> 16);
    const uint16_t slotIndex = static_cast<uint16_t>(cookie & 0xFFFFu);
    if (generation == 0u || slotIndex >= m_inhibitGenerations.size()) {
        return false;
    }
    return m_inhibitGenerations[slotIndex] == generation && (m_inhibitFlags[slotIndex] & kInhibitLive) != 0u;
}

void NightLightStore::clearExpiredTemporaryInhibitions() noexcept
{
    const std::size_t n = m_inhibitFlags.size();
    for (std::size_t i = 0; i < n; ++i) {
        if ((m_inhibitFlags[i] & (kInhibitLive | kInhibitTemporary)) != (kInhibitLive | kInhibitTemporary)) {
            continue;
        }
        m_inhibitFlags[i] = 0u;
        uint16_t nextGen = static_cast<uint16_t>(m_inhibitGenerations[i] + 1u);
        if (nextGen == 0u) {
            nextGen = 1u;
        }
        m_inhibitGenerations[i] = nextGen;
        m_inhibitFreeList.push_back(static_cast<uint16_t>(i));
        --m_liveInhibitions;
    }
    m_temporaryInhibitions = 0u;
    m_cold.resumeAt = {};
    m_needsResumeTimestamp = false;
}

NightLightEvalResult NightLightStore::evaluate(const QDateTime& now, bool scheduleChanged)
{
    const bool effectiveScheduleChanged = scheduleChanged || m_scheduleDirty;
    m_scheduleDirty = false;

    const Schedule::Phase phase = evaluatePhase(m_hot, m_cold, now);

    if (m_temporaryInhibitions > 0u) {
        if (m_needsResumeTimestamp || effectiveScheduleChanged) {
            m_cold.resumeAt = phase.nextTransition;
            m_needsResumeTimestamp = false;
        }
        if (m_cold.resumeAt.isValid() && now.isValid() && now >= m_cold.resumeAt) {
            clearExpiredTemporaryInhibitions();
        }
    }

    const bool nowInhibited = m_liveInhibitions > 0u;
    const int nowTarget = (!m_hot.enabled() || nowInhibited)
        ? int(ColorTemperature::Neutral)
        : Schedule::mixTemperature(m_hot.dayTemperature, m_hot.nightTemperature, phase.night);
    const bool nowActive = m_hot.available() && m_hot.enabled() && !nowInhibited && phase.night > 0.0;

    NightLightEvalResult result{};
    if (nowInhibited != m_hot.inhibited()) {
        setFlag(m_hot.flags, NightLightFlagInhibited, nowInhibited);
        result.changes |= NightLightChangeInhibited;
    }
    if (nowTarget != m_hot.targetTemperature) {
        m_hot.targetTemperature = nowTarget;
        result.changes |= NightLightChangeTarget;
    }
    if (nowActive != m_hot.active()) {
        setFlag(m_hot.flags, NightLightFlagActive, nowActive);
        result.changes |= NightLightChangeActive;
    }
    if (phase.nextTransition != m_cold.nextTransition) {
        m_cold.nextTransition = phase.nextTransition;
        result.changes |= NightLightChangeNextTransition;
    }
    m_cold.transitionEnd = phase.transitionEnd;
    setFlag(m_hot.flags, NightLightFlagTransitioning, phase.transitioning);

    const bool targetChanged = (result.changes & NightLightChangeTarget) != 0u;
    if (targetChanged || !m_hot.fading() || m_hot.fadeDuration == 0) {
        if (m_hot.fadeDuration > 0 && std::abs(m_hot.targetTemperature - m_hot.currentTemperature) > kSnapKelvin) {
            m_hot.fadeFrom = m_hot.currentTemperature;
            setFlag(m_hot.flags, NightLightFlagFading, true);
            result.fadeAction = FadeTimerAction::Start;
        } else {
            setFlag(m_hot.flags, NightLightFlagFading, false);
            result.fadeAction = FadeTimerAction::Stop;
            if (m_hot.currentTemperature != m_hot.targetTemperature) {
                m_hot.currentTemperature = m_hot.targetTemperature;
                result.changes |= NightLightChangeCurrent;
            }
        }
    }

    result.backendActive = shouldHoldBackend();

    qint64 wait = phase.transitioning ? kTransitionStepMs : kMaximumWaitMs;
    const auto clampWait = [&wait, &now](const QDateTime& moment) {
        if (moment.isValid() && now.isValid()) {
            wait = std::min(wait, std::max<qint64>(1, now.msecsTo(moment)));
        }
    };
    clampWait(phase.transitionEnd);
    clampWait(phase.nextTransition);
    if (m_temporaryInhibitions > 0u) {
        clampWait(m_cold.resumeAt);
    }
    result.nextWakeMs = wait;
    return result;
}

NightLightFadeResult NightLightStore::stepFade(qint64 elapsedMs) noexcept
{
    if (!m_hot.fading()) {
        return {NightLightChangeNone, true, shouldHoldBackend()};
    }
    NightLightFadeResult result{};
    const double progress =
        m_hot.fadeDuration > 0 ? static_cast<double>(elapsedMs) / static_cast<double>(m_hot.fadeDuration) : 1.0;
    int nextKelvin = m_hot.targetTemperature;
    if (progress >= 1.0) {
        setFlag(m_hot.flags, NightLightFlagFading, false);
        result.stopFadeTimer = true;
    } else {
        nextKelvin = Schedule::fadeTemperature(m_hot.fadeFrom, m_hot.targetTemperature, progress);
    }
    if (nextKelvin != m_hot.currentTemperature) {
        m_hot.currentTemperature = nextKelvin;
        result.changes |= NightLightChangeCurrent;
    }
    result.backendActive = shouldHoldBackend();
    return result;
}

} // namespace PhosphorServiceNightLight
