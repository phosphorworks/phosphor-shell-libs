// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceNotifications/phosphorservicenotifications_export.h>

#include <QImage>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <cstdint>
#include <limits>
#include <memory_resource>
#include <vector>

namespace PhosphorServiceNotifications {

/// Generational handle into a NotificationStore slot map.
/// Stale handles fail lookup safely after close because the slot generation increments.
struct NotificationHandle
{
    static constexpr uint32_t kInvalidIndex = std::numeric_limits<uint32_t>::max();

    uint32_t index = kInvalidIndex;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return index != kInvalidIndex && generation != 0;
    }

    [[nodiscard]] constexpr bool operator==(const NotificationHandle& other) const noexcept = default;
};

/// Spec urgency levels (the `urgency` hint byte).
enum class NotificationUrgency : uint8_t {
    Low = 0,
    Normal = 1,
    Critical = 2,
};

/// Spec close-reason codes for NotificationClosed.
enum class CloseReason : uint8_t {
    Expired = 1,
    Dismissed = 2,
    ClosedByCall = 3,
    Undefined = 4,
};

/// Compact per-notification boolean flags stored in the hot SoA table.
enum NotificationFlag : uint8_t {
    FlagNone = 0,
    FlagResident = 1u << 0,
    FlagTransient = 1u << 1,
    FlagSuppressSound = 1u << 2,
    FlagPaused = 1u << 3,
    FlagHasExpiry = 1u << 4,
    FlagHasImage = 1u << 5,
    FlagHasInlineReply = 1u << 6,
};

/// Decoded payload passed into NotificationStore::ingest.
struct NotificationInput
{
    uint32_t replacesId = 0;
    QString appName;
    QString appIcon;
    QString summary;
    QString body;
    QStringList actions;
    QString category;
    QString desktopEntry;
    QImage image;
    QVariantMap hints;
    QString sender;
    NotificationUrgency urgency = NotificationUrgency::Normal;
    int32_t value = -1;
    int32_t expireTimeout = -1;
    bool resident = false;
    bool transient = false;
    bool suppressSound = false;
};

/// Cold metadata kept separate from hot lifecycle and scheduling arrays.
struct NotificationCold
{
    QString appName;
    QString appIcon;
    QString summary;
    QString body;
    QStringList actions;
    QString category;
    QString desktopEntry;
    QImage image;
    QVariantMap hints;
    QString sender;
};

/// Entry in the flat ascending-id order table.
struct NotificationOrderEntry
{
    uint32_t id = 0;
    NotificationHandle handle{};
};

/// Result of NotificationStore::ingest.
struct IngestResult
{
    NotificationHandle handle{};
    uint32_t id = 0;
    uint32_t orderIndex = 0;
    bool replaced = false;
};

/// Result of validating an action or inline reply against a live notification.
struct ActionCheckResult
{
    bool valid = false;
    bool shouldClose = false;
};

class NotificationModel;

/**
 * @brief Data-oriented state store for live notifications.
 *
 * Holds no QObject, no QTimer, and no D-Bus transport. Entities are addressed
 * by generational NotificationHandle values backed by a dense slot map with
 * Structure-of-Arrays (SoA) hot/cold separation:
 *
 * - Hot arrays: handles, ids, urgencies, bitmask flags, progress values,
 *   expire timeouts, monotonic deadlines, paused remaining lifetimes, and
 *   creation timestamps.
 * - Cold array: strings, action lists, decoded QImage, raw hints, and sender.
 * - Order array: flat ascending-id index for O(log N) id lookup and O(1)
 *   monotonic append.
 *
 * After capacity warm-up, steady-state ingest, replace, pause, resume, expiry
 * sweeps, and close perform zero container heap allocations.
 */
class PHOSPHORSERVICENOTIFICATIONS_EXPORT NotificationStore
{
public:
    static constexpr int64_t kNoDeadline = std::numeric_limits<int64_t>::max();
    static constexpr int32_t kDefaultExpireMs = 5000;

    NotificationStore() = default;

    /// Pre-allocate slot, hot, cold, and order tables for @p capacity entries.
    void reserve(uint32_t capacity);

    /// Number of currently live notifications (excludes slots in closing state).
    [[nodiscard]] uint32_t liveCount() const noexcept;
    [[nodiscard]] bool isEmpty() const noexcept;
    /// Highest slot index allocated so far (bounds external slot-indexed tables).
    [[nodiscard]] uint32_t slotCapacity() const noexcept;

    [[nodiscard]] int32_t defaultExpireTimeout() const noexcept;
    void setDefaultExpireTimeout(int32_t ms) noexcept;

    /// True if @p handle refers to a live notification.
    [[nodiscard]] bool isAlive(NotificationHandle handle) const noexcept;
    /// True if @p handle refers to a live or mid-close notification whose fields
    /// are still readable during NotificationClosed dispatch.
    [[nodiscard]] bool isReadable(NotificationHandle handle) const noexcept;

    /// Locate a live notification by spec id in O(log N).
    [[nodiscard]] NotificationHandle findById(uint32_t id) const noexcept;
    /// Locate a live notification's ascending-id order index, or NotificationHandle::kInvalidIndex.
    [[nodiscard]] uint32_t findOrderIndex(uint32_t id) const noexcept;

    /// Ascending-id ordered live table (for models and snapshots).
    [[nodiscard]] const std::vector<NotificationOrderEntry>& ordered() const noexcept;

    /// Ingest a new notification or replace an existing live notification in place.
    /// @p nowMonotonicMs drives expiry deadlines. @p nowEpochMs records the initial
    /// creation timestamp and is preserved across replacements.
    [[nodiscard]] IngestResult ingest(const NotificationInput& input, int64_t nowMonotonicMs, int64_t nowEpochMs);

    /// Pause or resume expiry for @p handle at @p nowMonotonicMs.
    /// Returns true if the paused state changed.
    bool setExpiryPaused(NotificationHandle handle, bool paused, int64_t nowMonotonicMs) noexcept;

    /// Two-phase close: beginClose removes @p handle from the live set and
    /// ascending-id order while keeping its data readable during signal dispatch.
    bool beginClose(NotificationHandle handle, uint32_t* outId = nullptr, uint32_t* outOrderIndex = nullptr) noexcept;
    /// Second phase: swap-and-pop dense storage, bump generation, and free slot.
    void finalizeClose(NotificationHandle handle) noexcept;
    /// Single-step close for callers that do not emit re-entrant boundary signals.
    bool close(NotificationHandle handle) noexcept;

    /// Earliest monotonic expiry deadline across all active expiring entries,
    /// or kNoDeadline when no notification will auto-expire.
    [[nodiscard]] int64_t nextDeadlineMs() const noexcept;
    /// Count of live notifications currently armed with an active expiry deadline.
    [[nodiscard]] uint32_t activeExpiryCount() const noexcept
    {
        return m_activeExpiryCount;
    }

    /// Collect all live notifications with deadline <= @p nowMonotonicMs into @p out,
    /// ordered by ascending spec id. Uses a flat linear pass over deadlines.
    void collectExpired(int64_t nowMonotonicMs, std::pmr::vector<NotificationHandle>& out) const;
    void collectExpired(int64_t nowMonotonicMs, std::vector<NotificationHandle>& out) const;

    /// Validate an action invocation against a live notification.
    [[nodiscard]] ActionCheckResult checkAction(NotificationHandle handle, const QString& actionKey) const;
    /// Validate an inline reply against a live notification.
    [[nodiscard]] ActionCheckResult checkReply(NotificationHandle handle, const QString& text) const;

    // ─── Hot field accessors (valid while isReadable(handle)) ────────────────
    [[nodiscard]] uint32_t id(NotificationHandle handle) const noexcept;
    [[nodiscard]] NotificationUrgency urgency(NotificationHandle handle) const noexcept;
    [[nodiscard]] uint8_t flags(NotificationHandle handle) const noexcept;
    [[nodiscard]] bool isResident(NotificationHandle handle) const noexcept;
    [[nodiscard]] bool isTransient(NotificationHandle handle) const noexcept;
    [[nodiscard]] bool isSuppressSound(NotificationHandle handle) const noexcept;
    [[nodiscard]] bool isPaused(NotificationHandle handle) const noexcept;
    [[nodiscard]] bool hasExpiry(NotificationHandle handle) const noexcept;
    [[nodiscard]] bool hasImage(NotificationHandle handle) const noexcept;
    [[nodiscard]] bool hasInlineReply(NotificationHandle handle) const noexcept;
    [[nodiscard]] int32_t value(NotificationHandle handle) const noexcept;
    [[nodiscard]] int32_t expireTimeout(NotificationHandle handle) const noexcept;
    [[nodiscard]] int64_t deadlineMs(NotificationHandle handle) const noexcept;
    [[nodiscard]] int32_t remainingMs(NotificationHandle handle) const noexcept;
    [[nodiscard]] int64_t timestampMs(NotificationHandle handle) const noexcept;

    // ─── Cold record accessor (nullptr when !isReadable(handle)) ─────────────
    [[nodiscard]] const NotificationCold* cold(NotificationHandle handle) const noexcept;

private:
    friend class NotificationModel;

    enum SlotState : uint8_t {
        SlotFree = 0,
        SlotAlive = 1,
        SlotClosing = 2,
    };

    struct Slot
    {
        uint32_t generation = 1;
        uint32_t denseIndex = NotificationHandle::kInvalidIndex;
        uint8_t state = SlotFree;
    };

    // Fast dense-index accessors for NotificationModel::data() after resolving once.
    [[nodiscard]] uint32_t resolveReadableDense(NotificationHandle handle) const noexcept
    {
        if (handle.index >= m_slots.size() || handle.generation == 0)
            return NotificationHandle::kInvalidIndex;
        const Slot& slot = m_slots[handle.index];
        if (slot.state == SlotFree || slot.generation != handle.generation)
            return NotificationHandle::kInvalidIndex;
        return slot.denseIndex;
    }
    [[nodiscard]] uint32_t idAtDense(uint32_t dense) const noexcept
    {
        return m_ids[dense];
    }
    [[nodiscard]] NotificationUrgency urgencyAtDense(uint32_t dense) const noexcept
    {
        return static_cast<NotificationUrgency>(m_urgencies[dense]);
    }
    [[nodiscard]] uint8_t flagsAtDense(uint32_t dense) const noexcept
    {
        return m_flags[dense];
    }
    [[nodiscard]] int32_t valueAtDense(uint32_t dense) const noexcept
    {
        return m_values[dense];
    }
    [[nodiscard]] int32_t expireTimeoutAtDense(uint32_t dense) const noexcept
    {
        return m_expireTimeouts[dense];
    }
    [[nodiscard]] int64_t timestampMsAtDense(uint32_t dense) const noexcept
    {
        return m_timestampsMs[dense];
    }
    [[nodiscard]] const NotificationCold& coldAtDense(uint32_t dense) const noexcept
    {
        return m_cold[dense];
    }

    template<typename Vector>
    void collectExpiredImpl(int64_t nowMonotonicMs, Vector& out) const;

    [[nodiscard]] uint32_t resolveAlive(NotificationHandle handle) const noexcept;
    [[nodiscard]] uint32_t resolveReadable(NotificationHandle handle) const noexcept;
    [[nodiscard]] uint32_t allocateId() noexcept;
    [[nodiscard]] NotificationHandle allocateSlot(uint32_t denseIndex);
    void setDeadlineDense(uint32_t denseIndex, int64_t newDeadline) noexcept;
    void armExpiryDense(uint32_t denseIndex, int64_t nowMonotonicMs) noexcept;
    [[nodiscard]] bool containsId(uint32_t id) const noexcept;

    // Slot directory and free list.
    std::vector<Slot> m_slots;
    std::vector<uint32_t> m_freeSlots;

    // Dense hot SoA tables (indexed by denseIndex).
    std::vector<NotificationHandle> m_handles;
    std::vector<uint32_t> m_ids;
    std::vector<uint8_t> m_urgencies;
    std::vector<uint8_t> m_flags;
    std::vector<int32_t> m_values;
    std::vector<int32_t> m_expireTimeouts;
    std::vector<int64_t> m_deadlinesMs;
    std::vector<int32_t> m_remainingMs;
    std::vector<int64_t> m_timestampsMs;

    // Dense cold table (indexed by denseIndex).
    std::vector<NotificationCold> m_cold;

    // Flat ascending-id index (live entries only).
    std::vector<NotificationOrderEntry> m_order;

    uint32_t m_nextId = 0;
    uint32_t m_closingCount = 0;
    uint32_t m_activeExpiryCount = 0;
    int32_t m_defaultExpireMs = kDefaultExpireMs;
    mutable int64_t m_earliestDeadlineMs = kNoDeadline;
    mutable bool m_earliestDirty = false;
};

} // namespace PhosphorServiceNotifications
