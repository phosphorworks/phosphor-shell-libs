// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceMpris/phosphorservicempris_export.h>

#include <QString>
#include <QVariantMap>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory_resource>
#include <optional>
#include <vector>

namespace PhosphorServiceMpris {

class MprisHost;
class MprisPlayer;
class MprisPlayerModel;

/// Generational handle into an MprisStore slot map.
/// Stale handles fail lookup safely after removal because the slot generation increments.
struct MprisPlayerHandle
{
    static constexpr uint32_t kInvalidIndex = std::numeric_limits<uint32_t>::max();

    uint32_t index = kInvalidIndex;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return index != kInvalidIndex && generation != 0;
    }

    [[nodiscard]] constexpr bool operator==(const MprisPlayerHandle& other) const noexcept = default;
};

/// Playback state matching MprisPlayer::PlaybackState wire constants.
enum class MprisPlaybackState : uint8_t {
    Stopped = 0,
    Playing = 1,
    Paused = 2,
};

/// Loop state matching MprisPlayer::LoopState wire constants.
enum class MprisLoopState : uint8_t {
    LoopNone = 0,
    LoopTrack = 1,
    LoopPlaylist = 2,
};

/// Compact capability and internal refresh flags stored in the hot SoA table.
enum MprisCapabilityFlag : uint16_t {
    MprisCapNone = 0,
    MprisCapCanPlay = 1u << 0,
    MprisCapCanPause = 1u << 1,
    MprisCapCanSeek = 1u << 2,
    MprisCapCanGoNext = 1u << 3,
    MprisCapCanGoPrevious = 1u << 4,
    MprisCapCanControl = 1u << 5,
    MprisCapShuffle = 1u << 6,
    MprisFlagArtUrlResolved = 1u << 7,
    MprisFlagRefreshPendingRoot = 1u << 8,
    MprisFlagRefreshPendingPlayer = 1u << 9,
    // The player has the property. MPRIS makes Shuffle and LoopStatus optional,
    // and some players leave out Volume too.
    MprisCapHasVolume = 1u << 10,
    MprisCapHasShuffle = 1u << 11,
    MprisCapHasLoopStatus = 1u << 12,
    // The last metadata has the ID of a track, as SetPosition needs it.
    MprisCapHasTrackId = 1u << 13,
};

/// Bitmask describing which fields changed during a store mutation.
enum MprisChangeFlag : uint32_t {
    MprisChangeNone = 0,
    MprisChangeIdentity = 1u << 0,
    MprisChangeDesktopEntry = 1u << 1,
    MprisChangePlaybackState = 1u << 2,
    MprisChangeMetadata = 1u << 3,
    MprisChangePosition = 1u << 4,
    MprisChangeVolume = 1u << 5,
    MprisChangeRate = 1u << 6,
    MprisChangeLoopState = 1u << 7,
    MprisChangeShuffle = 1u << 8,
    MprisChangeCanPlay = 1u << 9,
    MprisChangeCanPause = 1u << 10,
    MprisChangeCanSeek = 1u << 11,
    MprisChangeCanGoNext = 1u << 12,
    MprisChangeCanGoPrevious = 1u << 13,
    MprisChangeCanControl = 1u << 14,
};
using MprisChangeFlags = uint32_t;

/// Result of an optimistic local volume update.
struct MprisVolumeUpdate
{
    bool valid = false;
    bool changed = false;
    double clamped = 0.0;
};

/// Cold player strings and track metadata kept separate from hot playback arrays.
struct MprisPlayerCold
{
    QString serviceName;
    QString busOwner;
    QString identity;
    QString desktopEntry;
    QString trackTitle;
    QString trackArtist;
    QString trackAlbum;
    QString trackArtUrl;
    QString trackId;
};

/**
 * @brief Data-oriented state store for discovered MPRIS2 media players.
 *
 * Holds no QObject, no D-Bus sockets, no QTimer objects, and no Qt signals.
 * Live players reside in a generational slot map with Structure-of-Arrays (SoA)
 * hot/cold separation:
 *
 * - Hot arrays: handles, service and bus-owner hashes, position and length in
 *   microseconds, volume, rate, playback and loop states, capability/refresh
 *   bitfields, position tick counters, and artwork retry schedules.
 * - Cold array: service name, unique bus owner, identity, desktop entry, and
 *   track metadata strings.
 * - Order array: flat discovery-order vector of 8-byte MprisPlayerHandle values.
 *
 * Batch passes (`tickPositions`, `tickArtRetries`, `collectByBusOwner`) write
 * into caller-provided `std::pmr::vector` scratch buffers so steady-state ticks
 * and lookups allocate zero heap memory.
 */
class PHOSPHORSERVICEMPRIS_EXPORT MprisStore
{
public:
    static constexpr uint16_t kPositionResyncTicks = 30;
    static constexpr int64_t kPositionPollUs = 1000000;
    static constexpr int kMaxStringChars = 4096;
    static constexpr double kMaxRate = 64.0;
    static constexpr double kMaxSeekSeconds = 9.0e12;

    MprisStore() = default;
    MprisStore(const MprisStore&) = delete;
    MprisStore& operator=(const MprisStore&) = delete;
    MprisStore(MprisStore&& other) noexcept;
    MprisStore& operator=(MprisStore&& other) noexcept;

    /// Pre-allocate slot, hot, cold, and order tables for @p capacity players.
    void reserve(uint32_t capacity);

    [[nodiscard]] uint32_t count() const noexcept;
    [[nodiscard]] bool isEmpty() const noexcept;
    [[nodiscard]] uint32_t playingCount() const noexcept;
    [[nodiscard]] uint32_t artRetryPendingCount() const noexcept;
    [[nodiscard]] bool isAlive(MprisPlayerHandle handle) const noexcept;

    /// Ordered live handles (discovery order).
    [[nodiscard]] const std::vector<MprisPlayerHandle>& ordered() const noexcept;
    [[nodiscard]] MprisPlayerHandle handleAtRow(uint32_t row) const noexcept;
    [[nodiscard]] uint32_t rowOf(MprisPlayerHandle handle) const noexcept;

    /// True when @p service has the `org.mpris.MediaPlayer2.` prefix and a non-empty suffix.
    [[nodiscard]] static bool isValidServiceName(const QString& service) noexcept;
    /// True when @p url is valid and uses an allowed scheme (`file`, `http`, or `https`).
    [[nodiscard]] static bool isAllowedArtUrl(const QString& url);

    /// Add a player by service name and optional unique bus owner.
    /// Returns an invalid handle when @p serviceName is invalid or already present.
    [[nodiscard]] MprisPlayerHandle addPlayer(const QString& serviceName, const QString& busOwner = {});

    /// Remove a live player. Returns false when @p handle is stale.
    bool removePlayer(MprisPlayerHandle handle) noexcept;

    /// Remove all players while keeping reserved container capacity.
    void clear() noexcept;

    /// Locate a live player by well-known service name using hot hash pre-filtering.
    [[nodiscard]] MprisPlayerHandle findByService(const QString& serviceName) const noexcept;

    /// Collect all live players owned by unique bus name @p busOwner into @p out.
    void collectByBusOwner(const QString& busOwner, std::pmr::vector<MprisPlayerHandle>& out) const;

    /// Update the unique bus owner associated with @p handle.
    bool setBusOwner(MprisPlayerHandle handle, const QString& busOwner);

    /// Apply root-interface (`org.mpris.MediaPlayer2`) properties in a single pass.
    [[nodiscard]] MprisChangeFlags applyRoot(MprisPlayerHandle handle, const QVariantMap& props);

    /// Apply player-interface (`org.mpris.MediaPlayer2.Player`) properties in a single pass.
    /// Accepts Position only when @p fromGetAll is true.
    [[nodiscard]] MprisChangeFlags applyPlayer(MprisPlayerHandle handle, const QVariantMap& props,
                                               bool fromGetAll = false);

    /// Apply MPRIS Metadata map with track-change clearing and art-URL pinning.
    [[nodiscard]] bool applyMetadata(MprisPlayerHandle handle, const QVariantMap& meta);

    /// Apply a polled Position value (in microseconds). Returns true if position changed.
    [[nodiscard]] bool applyPosition(MprisPlayerHandle handle, int64_t posUs) noexcept;

    /// Apply an authoritative Seeked position (in microseconds) and reset the resync cadence.
    [[nodiscard]] bool applySeeked(MprisPlayerHandle handle, int64_t posUs) noexcept;

    /// Validate and clamp a requested volume to [0.0, 1.0] and update local state optimistically.
    [[nodiscard]] MprisVolumeUpdate setOptimisticVolume(MprisPlayerHandle handle, double volume) noexcept;

    /// Coalescing guards for in-flight GetAll refreshes.
    [[nodiscard]] bool tryBeginRootRefresh(MprisPlayerHandle handle) noexcept;
    void finishRootRefresh(MprisPlayerHandle handle) noexcept;
    [[nodiscard]] bool tryBeginPlayerRefresh(MprisPlayerHandle handle) noexcept;
    void finishPlayerRefresh(MprisPlayerHandle handle) noexcept;

    /// Advance playback position interpolation for all playing entries by one second.
    /// Populates @p outPositionChanged for interpolated moves and @p outResyncNeeded for drift resyncs.
    void tickPositions(std::pmr::vector<MprisPlayerHandle>& outPositionChanged,
                       std::pmr::vector<MprisPlayerHandle>& outResyncNeeded);

    /// Advance artwork retry timers by @p elapsedMs milliseconds.
    /// Populates @p outRefreshNeeded with players that need a deferred GetAll(Player) refresh.
    void tickArtRetries(uint16_t elapsedMs, std::pmr::vector<MprisPlayerHandle>& outRefreshNeeded);

    // ─── Hot and cold accessors ──────────────────────────────────────────────
    /// Playback state, or std::nullopt when @p handle is stale.
    [[nodiscard]] std::optional<MprisPlaybackState> playbackState(MprisPlayerHandle handle) const noexcept;
    /// Loop state, or std::nullopt when @p handle is stale.
    [[nodiscard]] std::optional<MprisLoopState> loopState(MprisPlayerHandle handle) const noexcept;
    /// Position in microseconds, or std::nullopt when @p handle is stale.
    [[nodiscard]] std::optional<int64_t> positionUs(MprisPlayerHandle handle) const noexcept;
    /// Track length in microseconds, or std::nullopt when @p handle is stale.
    [[nodiscard]] std::optional<int64_t> lengthUs(MprisPlayerHandle handle) const noexcept;
    /// Volume in [0.0, 1.0], or std::nullopt when @p handle is stale.
    [[nodiscard]] std::optional<double> volume(MprisPlayerHandle handle) const noexcept;
    /// Playback rate in [-64.0, 64.0], or std::nullopt when @p handle is stale.
    [[nodiscard]] std::optional<double> rate(MprisPlayerHandle handle) const noexcept;
    /// Capability and status bitmask, or std::nullopt when @p handle is stale.
    [[nodiscard]] std::optional<uint16_t> capabilities(MprisPlayerHandle handle) const noexcept;
    /// Pointer to the cold player record, or nullptr when @p handle is stale.
    [[nodiscard]] const MprisPlayerCold* cold(MprisPlayerHandle handle) const noexcept;

private:
    friend class MprisHost;
    friend class MprisPlayer;
    friend class MprisPlayerModel;

    enum SlotState : uint8_t {
        SlotFree = 0,
        SlotAlive = 1,
    };

    struct Slot
    {
        uint32_t generation = 1;
        uint32_t denseIndex = MprisPlayerHandle::kInvalidIndex;
        uint8_t state = SlotFree;
    };

    [[nodiscard]] uint32_t resolveAliveDense(MprisPlayerHandle handle) const noexcept
    {
        if (handle.index >= m_slots.size() || handle.generation == 0)
            return MprisPlayerHandle::kInvalidIndex;
        const Slot& slot = m_slots[handle.index];
        if (slot.state != SlotAlive || slot.generation != handle.generation)
            return MprisPlayerHandle::kInvalidIndex;
        return slot.denseIndex;
    }
    [[nodiscard]] const MprisPlayerCold& coldAtDense(uint32_t dense) const noexcept
    {
        return m_cold[dense];
    }
    [[nodiscard]] MprisPlaybackState playbackStateAtDense(uint32_t dense) const noexcept
    {
        return static_cast<MprisPlaybackState>(m_playbackState[dense]);
    }
    [[nodiscard]] MprisLoopState loopStateAtDense(uint32_t dense) const noexcept
    {
        return static_cast<MprisLoopState>(m_loopState[dense]);
    }
    [[nodiscard]] int64_t positionUsAtDense(uint32_t dense) const noexcept
    {
        return m_positionUs[dense];
    }
    [[nodiscard]] int64_t lengthUsAtDense(uint32_t dense) const noexcept
    {
        return m_lengthUs[dense];
    }
    [[nodiscard]] double volumeAtDense(uint32_t dense) const noexcept
    {
        return m_volume[dense];
    }
    [[nodiscard]] double rateAtDense(uint32_t dense) const noexcept
    {
        return m_rate[dense];
    }
    [[nodiscard]] uint16_t flagsAtDense(uint32_t dense) const noexcept
    {
        return m_flags[dense];
    }

    void ensureInsertCapacity();
    [[nodiscard]] MprisPlayerHandle allocateSlot(uint32_t denseIndex) noexcept;
    void removeDense(uint32_t denseIndex) noexcept;
    bool applyMetadataAtDense(uint32_t dense, const QVariantMap& meta);
    void completeArtRetryAtDense(uint32_t dense) noexcept;

    // Slot directory and free list.
    std::vector<Slot> m_slots;
    std::vector<uint32_t> m_freeSlots;

    // Dense hot SoA arrays (indexed by denseIndex).
    std::vector<MprisPlayerHandle> m_handles;
    std::vector<std::size_t> m_serviceHashes;
    std::vector<std::size_t> m_ownerHashes;
    std::vector<int64_t> m_positionUs;
    std::vector<int64_t> m_lengthUs;
    std::vector<double> m_volume;
    std::vector<double> m_rate;
    std::vector<uint8_t> m_playbackState;
    std::vector<uint8_t> m_loopState;
    std::vector<uint16_t> m_flags;
    std::vector<uint16_t> m_positionTickCount;
    std::vector<uint8_t> m_artRetryStage;
    std::vector<uint16_t> m_artRetryElapsedMs;

    // Dense cold array (indexed by denseIndex).
    std::vector<MprisPlayerCold> m_cold;

    // Flat discovery-order row index.
    std::vector<MprisPlayerHandle> m_order;

    uint32_t m_playingCount = 0;
    uint32_t m_artRetryPendingCount = 0;
};

} // namespace PhosphorServiceMpris
