// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorPopout/PopoutRequest.h>
#include <PhosphorPopout/phosphorpopout_export.h>

#include <QString>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory_resource>
#include <optional>
#include <vector>

namespace PhosphorPopout {

/// Generational handle into a PopoutArbiter slot map.
/// Stale handles fail lookup safely after removal because the slot generation increments.
struct PopoutHandle
{
    static constexpr uint32_t kInvalidIndex = std::numeric_limits<uint32_t>::max();

    uint32_t index = kInvalidIndex;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return index != kInvalidIndex && generation != 0;
    }

    [[nodiscard]] constexpr bool operator==(const PopoutHandle& other) const noexcept = default;
};

/// Cold string identity and scope metadata kept separate from hot arbitration arrays.
struct PopoutCold
{
    QString transportHandle;
    QString popoutId;
    QString scope;
};

/// Tagged arbitration outcome returned by PopoutArbiter::evaluateOpen.
enum class OpenDecision : uint8_t {
    Allow = 0,
    RejectDuplicateId = 1,
    RejectModalActive = 2,
};

/// Pre-open arbitration plan computed without mutating state.
struct OpenPlan
{
    OpenDecision decision = OpenDecision::Allow;
    PopoutHandle scopeVictim{};
    bool sweepAllCooperatives = false;
};

/// Result of inserting a popout into PopoutArbiter.
struct InsertResult
{
    PopoutHandle handle{};
    bool modalActivated = false;
    bool modalDeactivated = false;
};

/// Result of removing a popout from PopoutArbiter.
struct RemoveResult
{
    bool removed = false;
    bool modalDeactivated = false;
    QString popoutId;
    QString transportHandle;
};

/**
 * @brief Data-oriented arbitration table for open popouts.
 *
 * Holds no QObject, no transport, and no Qt signals. Open popouts live in a
 * generational slot map with Structure-of-Arrays (SoA) hot/cold separation:
 *
 * - Hot arrays: handles, 1-byte ExclusiveMode tags, and precomputed hashes for
 *   transport handle, popoutId, and scope so lookups skip cold strings on
 *   mismatches.
 * - Cold array: QString transportHandle, popoutId, and scope values.
 *
 * After capacity warm-up, steady-state open, swap, modal suppression, lookup,
 * and close operations perform zero container heap allocations.
 */
class PHOSPHORPOPOUT_EXPORT PopoutArbiter
{
public:
    PopoutArbiter() = default;
    PopoutArbiter(const PopoutArbiter&) = delete;
    PopoutArbiter& operator=(const PopoutArbiter&) = delete;
    PopoutArbiter(PopoutArbiter&&) noexcept = default;
    PopoutArbiter& operator=(PopoutArbiter&&) noexcept = default;

    /// Pre-allocate slot, hot, and cold tables for @p capacity open popouts.
    void reserve(uint32_t capacity);

    [[nodiscard]] uint32_t count() const noexcept;
    [[nodiscard]] bool isEmpty() const noexcept;
    [[nodiscard]] uint32_t modalCount() const noexcept;
    [[nodiscard]] uint32_t cooperativeCount() const noexcept;
    [[nodiscard]] bool isModalActive() const noexcept;

    /// True when @p handle refers to a currently open popout.
    [[nodiscard]] bool isAlive(PopoutHandle handle) const noexcept;

    /// Locate an open popout by its transport handle, popoutId, or cooperative scope.
    [[nodiscard]] PopoutHandle findByTransportHandle(const QString& transportHandle) const noexcept;
    [[nodiscard]] PopoutHandle findByPopoutId(const QString& popoutId) const noexcept;
    [[nodiscard]] PopoutHandle findCooperativeInScope(const QString& scope) const noexcept;

    /// Return the transport handle for @p popoutId, or an empty string when closed.
    [[nodiscard]] QString transportHandleForId(const QString& popoutId) const;
    [[nodiscard]] bool isOpen(const QString& popoutId) const noexcept;

    /// Evaluate exclusivity policy for a prospective open request without mutating tables.
    [[nodiscard]] OpenPlan evaluateOpen(const QString& popoutId, const QString& scope,
                                        ExclusiveMode mode) const noexcept;

    /// Insert or update an open popout keyed by @p transportHandle.
    [[nodiscard]] InsertResult insert(const QString& transportHandle, const QString& popoutId, const QString& scope,
                                      ExclusiveMode mode);

    /// Remove an open popout by generational handle or transport handle.
    [[nodiscard]] RemoveResult remove(PopoutHandle handle) noexcept;
    [[nodiscard]] RemoveResult removeByTransportHandle(const QString& transportHandle) noexcept;

    /// Collect all Cooperative or all open popout handles into a caller-supplied buffer.
    void collectCooperatives(std::pmr::vector<PopoutHandle>& out) const;
    void collectCooperatives(std::vector<PopoutHandle>& out) const;
    void collectAll(std::pmr::vector<PopoutHandle>& out) const;
    void collectAll(std::vector<PopoutHandle>& out) const;

    /// Hot and cold accessors for a live @p handle.
    /// Returns std::nullopt / nullptr when @p handle is invalid or stale.
    [[nodiscard]] std::optional<ExclusiveMode> mode(PopoutHandle handle) const noexcept;
    [[nodiscard]] const PopoutCold* cold(PopoutHandle handle) const noexcept;

private:
    enum SlotState : uint8_t {
        SlotFree = 0,
        SlotAlive = 1,
    };

    struct Slot
    {
        uint32_t generation = 1;
        uint32_t denseIndex = PopoutHandle::kInvalidIndex;
        uint8_t state = SlotFree;
    };

    template<typename Vector>
    void collectCooperativesImpl(Vector& out) const;
    template<typename Vector>
    void collectAllImpl(Vector& out) const;

    [[nodiscard]] uint32_t resolveAlive(PopoutHandle handle) const noexcept;
    void ensureInsertCapacity();
    [[nodiscard]] PopoutHandle allocateSlot(uint32_t denseIndex) noexcept;
    [[nodiscard]] RemoveResult removeAtDense(uint32_t denseIndex) noexcept;

    // Slot directory and free list.
    std::vector<Slot> m_slots;
    std::vector<uint32_t> m_freeSlots;

    // Dense hot SoA arrays (indexed by denseIndex).
    std::vector<PopoutHandle> m_handles;
    std::vector<uint8_t> m_modes;
    std::vector<std::size_t> m_transportHashes;
    std::vector<std::size_t> m_popoutIdHashes;
    std::vector<std::size_t> m_scopeHashes;

    // Dense cold array (indexed by denseIndex).
    std::vector<PopoutCold> m_cold;

    uint32_t m_modalCount = 0;
    uint32_t m_cooperativeCount = 0;
};

} // namespace PhosphorPopout
