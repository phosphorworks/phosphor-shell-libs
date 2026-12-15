// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "AudioSpectrumStore.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <utility>

namespace {

uint32_t nextGeneration(uint32_t current) noexcept
{
    const uint32_t next = current + 1;
    return next == 0 ? 1 : next;
}

std::size_t grownCapacity(std::size_t currentCap, std::size_t required, std::size_t limit) noexcept
{
    constexpr std::size_t kMinGrowth = 8;
    const std::size_t doubled = currentCap > limit / 2 ? limit : currentCap * 2;
    return std::min(limit, std::max({kMinGrowth, required, doubled}));
}

} // namespace

AudioSpectrumStore::AudioSpectrumStore(AudioSpectrumStore&& other) noexcept
    : m_samples(other.m_samples)
    , m_sampleCount(std::exchange(other.m_sampleCount, std::size_t{0}))
    , m_generations(std::move(other.m_generations))
    , m_alive(std::move(other.m_alive))
    , m_active(std::move(other.m_active))
    , m_freeSlots(std::move(other.m_freeSlots))
    , m_activeCount(std::exchange(other.m_activeCount, uint32_t{0}))
{
}

AudioSpectrumStore& AudioSpectrumStore::operator=(AudioSpectrumStore&& other) noexcept
{
    if (this != &other) {
        m_samples = other.m_samples;
        m_sampleCount = std::exchange(other.m_sampleCount, std::size_t{0});
        m_generations = std::move(other.m_generations);
        m_alive = std::move(other.m_alive);
        m_active = std::move(other.m_active);
        m_freeSlots = std::move(other.m_freeSlots);
        m_activeCount = std::exchange(other.m_activeCount, uint32_t{0});
    }
    return *this;
}

void AudioSpectrumStore::reserveConsumers(std::size_t capacity)
{
    ensureConsumerCapacity(capacity);
}

void AudioSpectrumStore::ensureConsumerCapacity(std::size_t capacity)
{
    if (capacity > kMaxConsumers) {
        return;
    }
    const std::size_t minCap =
        std::min({m_generations.capacity(), m_alive.capacity(), m_active.capacity(), m_freeSlots.capacity()});
    if (capacity <= minCap) {
        return;
    }
    m_generations.reserve(capacity);
    m_alive.reserve(capacity);
    m_active.reserve(capacity);
    m_freeSlots.reserve(capacity);
}

SpectrumConsumerHandle AudioSpectrumStore::registerConsumer()
{
    if (!m_freeSlots.empty()) {
        const uint32_t idx = m_freeSlots.back();
        m_freeSlots.pop_back();
        m_alive[idx] = 1;
        m_active[idx] = 0;
        return {idx, m_generations[idx]};
    }

    if (m_generations.size() >= kMaxConsumers) {
        return {};
    }

    const std::size_t nextSize = m_generations.size() + 1;
    const std::size_t minCap =
        std::min({m_generations.capacity(), m_alive.capacity(), m_active.capacity(), m_freeSlots.capacity()});
    if (nextSize > minCap) {
        ensureConsumerCapacity(grownCapacity(minCap, nextSize, kMaxConsumers));
    }

    const auto idx = static_cast<uint32_t>(m_generations.size());
    constexpr uint32_t initialGeneration = 1;
    m_generations.push_back(initialGeneration);
    m_alive.push_back(1);
    m_active.push_back(0);
    return {idx, initialGeneration};
}

SpectrumConsumerUpdate AudioSpectrumStore::unregisterConsumer(SpectrumConsumerHandle handle) noexcept
{
    if (!isValid(handle)) {
        return {};
    }

    const bool wasActive = m_active[handle.index] != 0;
    m_alive[handle.index] = 0;
    m_active[handle.index] = 0;
    m_generations[handle.index] = nextGeneration(m_generations[handle.index]);
    assert(m_freeSlots.size() < m_freeSlots.capacity());
    if (m_freeSlots.size() < m_freeSlots.capacity()) {
        m_freeSlots.push_back(handle.index);
    }

    if (!wasActive) {
        return {};
    }

    assert(m_activeCount > 0);
    if (m_activeCount > 0) {
        --m_activeCount;
    }
    return {m_activeCount == 0 ? SpectrumCaptureTransition::Stop : SpectrumCaptureTransition::None, true};
}

SpectrumConsumerUpdate AudioSpectrumStore::setConsumerActive(SpectrumConsumerHandle handle, bool active) noexcept
{
    if (!isValid(handle)) {
        return {};
    }

    const bool wasActive = m_active[handle.index] != 0;
    if (wasActive == active) {
        return {};
    }

    m_active[handle.index] = active ? 1 : 0;
    if (active) {
        ++m_activeCount;
        return {m_activeCount == 1 ? SpectrumCaptureTransition::Start : SpectrumCaptureTransition::None, true};
    }

    assert(m_activeCount > 0);
    if (m_activeCount > 0) {
        --m_activeCount;
    }
    return {m_activeCount == 0 ? SpectrumCaptureTransition::Stop : SpectrumCaptureTransition::None, true};
}

bool AudioSpectrumStore::isValid(SpectrumConsumerHandle handle) const noexcept
{
    if (handle.isNull() || handle.index >= m_generations.size()) {
        return false;
    }
    return m_alive[handle.index] != 0 && m_generations[handle.index] == handle.generation;
}

bool AudioSpectrumStore::isActive(SpectrumConsumerHandle handle) const noexcept
{
    return isValid(handle) && m_active[handle.index] != 0;
}

void AudioSpectrumStore::updateSamples(std::span<const float> values) noexcept
{
    const std::size_t count = std::min(values.size(), kMaxSamples);
    for (std::size_t i = 0; i < count; ++i) {
        const float value = values[i];
        m_samples[i] = std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : 0.0f;
    }
    m_sampleCount = count;
}

float AudioSpectrumStore::sampleAt(float normalizedPosition) const noexcept
{
    if (m_sampleCount == 0 || !std::isfinite(normalizedPosition)) {
        return 0.0f;
    }
    if (m_sampleCount == 1) {
        return m_samples[0];
    }

    const float clamped = std::clamp(normalizedPosition, 0.0f, 1.0f);
    const float scaled = clamped * static_cast<float>(m_sampleCount - 1);
    const auto idx = static_cast<std::size_t>(scaled);
    const std::size_t next = std::min(idx + 1, m_sampleCount - 1);
    const float frac = scaled - static_cast<float>(idx);
    return m_samples[idx] * (1.0f - frac) + m_samples[next] * frac;
}
