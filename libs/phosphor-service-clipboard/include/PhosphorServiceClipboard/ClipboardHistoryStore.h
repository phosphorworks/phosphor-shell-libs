// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceClipboard/phosphorserviceclipboard_export.h>

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace PhosphorServiceClipboard {

class ClipboardHistoryModel;

/// Generational handle into a ClipboardHistoryStore slot map.
/// Stale handles fail lookup safely after removal because the slot generation increments.
struct ClipboardHandle
{
    static constexpr uint32_t kInvalidIndex = std::numeric_limits<uint32_t>::max();

    uint32_t index = kInvalidIndex;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return index != kInvalidIndex && generation != 0;
    }

    [[nodiscard]] constexpr bool operator==(const ClipboardHandle& other) const noexcept = default;
};

/// Compact per-entry flags stored in the hot SoA table.
enum ClipboardEntryFlag : uint8_t {
    ClipboardFlagNone = 0,
    ClipboardFlagSensitive = 1u << 0,
};

/// Cold clipboard payload and display strings kept separate from hot dedup arrays.
struct ClipboardCold
{
    QByteArray content;
    QString mimeType;
    QStringList offeredTypes;
    QString preview;
};

/**
 * @brief Data-oriented in-memory history store for clipboard entries.
 *
 * Holds no QObject, no Wayland state, and no Qt signals. Entries live in a
 * generational slot map with Structure-of-Arrays (SoA) hot/cold separation:
 *
 * - Hot arrays: handles, 64-bit content and MIME hashes, content byte sizes,
 *   capture timestamps in epoch milliseconds, and 1-byte flags.
 * - Cold array: QByteArray content, MIME type, offered type list, and preview.
 * - Order array: flat most-recent-first vector of 8-byte ClipboardHandle values.
 *
 * Deduplication scans only contiguous hot hash and size columns before reading
 * cold byte buffers. After capacity warm-up, steady-state dedup, move-to-front,
 * eviction, and removal perform zero container heap allocations.
 */
class PHOSPHORSERVICECLIPBOARD_EXPORT ClipboardHistoryStore
{
public:
    static constexpr uint32_t kDefaultMaxEntries = 100;

    ClipboardHistoryStore() = default;
    ClipboardHistoryStore(const ClipboardHistoryStore&) = delete;
    ClipboardHistoryStore& operator=(const ClipboardHistoryStore&) = delete;
    ClipboardHistoryStore(ClipboardHistoryStore&&) noexcept = default;
    ClipboardHistoryStore& operator=(ClipboardHistoryStore&&) noexcept = default;

    /// Pre-allocate slot, hot, cold, and order tables for @p capacity entries.
    void reserve(uint32_t capacity);

    [[nodiscard]] uint32_t count() const noexcept;
    [[nodiscard]] bool isEmpty() const noexcept;
    [[nodiscard]] uint32_t maxEntries() const noexcept;
    void setMaxEntries(uint32_t max) noexcept;

    /// True when @p handle refers to a live entry in the store.
    [[nodiscard]] bool isAlive(ClipboardHandle handle) const noexcept;

    /// Ordered handles (most-recent first).
    [[nodiscard]] const std::vector<ClipboardHandle>& ordered() const noexcept;
    [[nodiscard]] ClipboardHandle handleAtRow(uint32_t row) const noexcept;

    /// Locate an existing duplicate by (content, mimeType) using hot hash and
    /// size pre-filtering. Returns the row index in ordered() or kInvalidIndex.
    [[nodiscard]] uint32_t findDuplicateRow(const QByteArray& content, const QString& mimeType) const noexcept;

    /// Move an existing row to row 0 and refresh its offered types and timestamp.
    /// Does not recompute preview or reallocate the slot.
    bool promoteRowToFront(uint32_t row, const QStringList& offeredTypes, int64_t timestampMs) noexcept;

    /// Insert a new entry at row 0 without enforcing the cap.
    /// Callers driving a QAbstractItemModel invoke evictTailToCap() inside a separate
    /// batch beginRemoveRows/endRemoveRows block.
    [[nodiscard]] ClipboardHandle prependNew(const QByteArray& content, const QString& mimeType,
                                             const QStringList& offeredTypes, const QString& preview,
                                             int64_t timestampMs, bool sensitive = false);

    /// Append an entry at the tail (used when seeding from disk in most-recent-first order).
    [[nodiscard]] ClipboardHandle appendExisting(const QByteArray& content, const QString& mimeType,
                                                 const QStringList& offeredTypes, const QString& preview,
                                                 int64_t timestampMs, bool sensitive = false);

    /// Remove the entry at @p row. Returns false when @p row is out of range.
    bool removeAtRow(uint32_t row) noexcept;

    /// Evict all entries at rows >= m_maxEntries from the tail.
    /// Returns the number of entries evicted.
    uint32_t evictTailToCap() noexcept;

    /// Remove all entries while keeping reserved container capacity.
    void clear() noexcept;

    // ─── Hot and cold accessors ──────────────────────────────────────────────
    /// Capture timestamp in epoch milliseconds, or std::nullopt when @p handle is stale.
    [[nodiscard]] std::optional<int64_t> timestampMs(ClipboardHandle handle) const noexcept;
    /// Materialized capture timestamp, or an invalid QDateTime when @p handle is stale.
    [[nodiscard]] QDateTime timestamp(ClipboardHandle handle) const;
    /// Payload size in bytes, or std::nullopt when @p handle is stale.
    [[nodiscard]] std::optional<qsizetype> contentSize(ClipboardHandle handle) const noexcept;
    /// Sensitivity flag, or std::nullopt when @p handle is stale.
    [[nodiscard]] std::optional<bool> isSensitive(ClipboardHandle handle) const noexcept;
    /// Pointer to the cold payload record, or nullptr when @p handle is stale.
    [[nodiscard]] const ClipboardCold* cold(ClipboardHandle handle) const noexcept;

    // ─── Pure policy helpers (QObject-free) ──────────────────────────────────
    [[nodiscard]] static QString preferredMimeType(const QStringList& mimeTypes);
    [[nodiscard]] static bool isSensitiveSelection(const QStringList& mimeTypes);
    [[nodiscard]] static QString makePreview(const QByteArray& content, const QString& mimeType);

private:
    friend class ClipboardHistoryModel;

    enum SlotState : uint8_t {
        SlotFree = 0,
        SlotAlive = 1,
    };

    struct Slot
    {
        uint32_t generation = 1;
        uint32_t denseIndex = ClipboardHandle::kInvalidIndex;
        uint8_t state = SlotFree;
    };

    struct ContentKey
    {
        qsizetype size = 0;
        std::size_t contentHash = 0;
        std::size_t mimeHash = 0;
    };

    [[nodiscard]] static ContentKey makeContentKey(const QByteArray& content, const QString& mimeType) noexcept;
    [[nodiscard]] uint32_t findDuplicateRow(const QByteArray& content, const QString& mimeType,
                                            ContentKey key) const noexcept;
    [[nodiscard]] ClipboardHandle prependNew(const QByteArray& content, const QString& mimeType,
                                             const QStringList& offeredTypes, const QString& preview,
                                             int64_t timestampMs, ContentKey key, bool sensitive = false);

    [[nodiscard]] uint32_t resolveAliveDense(ClipboardHandle handle) const noexcept
    {
        if (handle.index >= m_slots.size() || handle.generation == 0)
            return ClipboardHandle::kInvalidIndex;
        const Slot& slot = m_slots[handle.index];
        if (slot.state != SlotAlive || slot.generation != handle.generation)
            return ClipboardHandle::kInvalidIndex;
        return slot.denseIndex;
    }
    [[nodiscard]] const ClipboardCold& coldAtDense(uint32_t dense) const noexcept
    {
        return m_cold[dense];
    }
    [[nodiscard]] bool isSensitiveAtDense(uint32_t dense) const noexcept
    {
        return (m_flags[dense] & ClipboardFlagSensitive) != 0;
    }
    [[nodiscard]] QDateTime timestampAtDense(uint32_t dense) const
    {
        QDateTime& cached = m_cachedTimestamps[dense];
        if (!cached.isValid())
            cached = QDateTime::fromMSecsSinceEpoch(m_timestampsMs[dense]);
        return cached;
    }

    void ensureInsertCapacity();
    [[nodiscard]] ClipboardHandle allocateSlot(uint32_t denseIndex) noexcept;
    [[nodiscard]] ClipboardHandle insertDense(const QByteArray& content, const QString& mimeType,
                                              const QStringList& offeredTypes, const QString& preview,
                                              int64_t timestampMs, ContentKey key, bool sensitive);
    void removeDense(uint32_t denseIndex) noexcept;

    // Slot directory and free list.
    std::vector<Slot> m_slots;
    std::vector<uint32_t> m_freeSlots;

    // Dense hot SoA arrays (indexed by denseIndex).
    std::vector<ClipboardHandle> m_handles;
    std::vector<std::size_t> m_contentHashes;
    std::vector<std::size_t> m_mimeHashes;
    std::vector<qsizetype> m_contentSizes;
    std::vector<int64_t> m_timestampsMs;
    std::vector<uint8_t> m_flags;

    // Dense cold arrays (indexed by denseIndex).
    std::vector<ClipboardCold> m_cold;
    mutable std::vector<QDateTime> m_cachedTimestamps;

    // Flat most-recent-first row index.
    std::vector<ClipboardHandle> m_order;

    uint32_t m_maxEntries = kDefaultMaxEntries;
};

} // namespace PhosphorServiceClipboard
