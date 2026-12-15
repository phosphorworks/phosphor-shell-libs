// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Generational handle for an audio spectrum consumer slot.
struct SpectrumConsumerHandle
{
    static constexpr uint32_t kInvalidIndex = ~uint32_t{0};

    uint32_t index = kInvalidIndex;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isNull() const noexcept
    {
        return index == kInvalidIndex || generation == 0;
    }

    constexpr bool operator==(const SpectrumConsumerHandle&) const noexcept = default;
};

// Capture transition produced by a consumer state change.
enum class SpectrumCaptureTransition : uint8_t {
    None,
    Start,
    Stop,
};

// Result of activating, deactivating, or unregistering a consumer handle.
struct SpectrumConsumerUpdate
{
    SpectrumCaptureTransition capture = SpectrumCaptureTransition::None;
    bool countChanged = false;
};

// QObject-free store for sanitized spectrum samples and active consumers.
// Stores samples in a fixed inline buffer with zero heap allocations and tracks
// consumers in a generational slot map with structure-of-arrays tables.
class AudioSpectrumStore
{
public:
    static constexpr std::size_t kMaxSamples = 64;
    static constexpr std::size_t kMaxConsumers = SpectrumConsumerHandle::kInvalidIndex;

    AudioSpectrumStore() = default;
    ~AudioSpectrumStore() = default;

    AudioSpectrumStore(const AudioSpectrumStore&) = delete;
    AudioSpectrumStore& operator=(const AudioSpectrumStore&) = delete;
    AudioSpectrumStore(AudioSpectrumStore&& other) noexcept;
    AudioSpectrumStore& operator=(AudioSpectrumStore&& other) noexcept;

    // Pre-allocates consumer slot tables to hold at least capacity entries.
    void reserveConsumers(std::size_t capacity);

    // Allocates a new consumer slot in the inactive state.
    [[nodiscard]] SpectrumConsumerHandle registerConsumer();

    // Releases a consumer slot and invalidates all existing handles to it.
    [[nodiscard]] SpectrumConsumerUpdate unregisterConsumer(SpectrumConsumerHandle handle) noexcept;

    // Updates the active state of a live consumer slot.
    [[nodiscard]] SpectrumConsumerUpdate setConsumerActive(SpectrumConsumerHandle handle, bool active) noexcept;

    [[nodiscard]] bool isValid(SpectrumConsumerHandle handle) const noexcept;
    [[nodiscard]] bool isActive(SpectrumConsumerHandle handle) const noexcept;
    [[nodiscard]] uint32_t activeConsumerCount() const noexcept
    {
        return m_activeCount;
    }

    // Copies, clamps to [0, 1], and replaces non-finite values with 0.
    // Truncates input beyond kMaxSamples.
    void updateSamples(std::span<const float> values) noexcept;

    // Resets the active sample count to zero without releasing storage.
    void clearSamples() noexcept
    {
        m_sampleCount = 0;
    }

    [[nodiscard]] std::span<const float> samples() const noexcept
    {
        return {m_samples.data(), m_sampleCount};
    }

    [[nodiscard]] std::size_t sampleCount() const noexcept
    {
        return m_sampleCount;
    }

    // Returns the linearly interpolated sample at normalizedPosition in [0, 1].
    [[nodiscard]] float sampleAt(float normalizedPosition) const noexcept;

private:
    void ensureConsumerCapacity(std::size_t capacity);

    // Hot per-frame sample storage (fixed inline array, never allocates).
    std::array<float, kMaxSamples> m_samples{};
    std::size_t m_sampleCount = 0;

    // Generational consumer slot map (SoA).
    std::vector<uint32_t> m_generations;
    std::vector<uint8_t> m_alive;
    std::vector<uint8_t> m_active;
    std::vector<uint32_t> m_freeSlots;
    uint32_t m_activeCount = 0;
};
