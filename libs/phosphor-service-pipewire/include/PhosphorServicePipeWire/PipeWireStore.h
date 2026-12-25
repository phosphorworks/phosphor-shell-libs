// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServicePipeWire/phosphorservicepipewire_export.h>

#include <QHash>
#include <QList>
#include <QString>
#include <QStringView>

#include <cstddef>
#include <cstdint>
#include <memory_resource>
#include <span>
#include <vector>

namespace PhosphorServicePipeWire {

/// Tagged PipeWire audio media class for zero-allocation filtering and routing.
enum class PwMediaClass : uint8_t {
    Unknown = 0,
    AudioSink = 1,
    AudioSource = 2,
    StreamOutputAudio = 3,
    StreamInputAudio = 4,
};

/// Bitmask over known `PwMediaClass` values.
using PwMediaClassMask = uint8_t;

inline constexpr PwMediaClassMask kMediaClassNone = 0u;
inline constexpr PwMediaClassMask kMediaClassAudioSink = 1u << 0;
inline constexpr PwMediaClassMask kMediaClassAudioSource = 1u << 1;
inline constexpr PwMediaClassMask kMediaClassStreamOutputAudio = 1u << 2;
inline constexpr PwMediaClassMask kMediaClassStreamInputAudio = 1u << 3;
inline constexpr PwMediaClassMask kMediaClassAllAudio =
    kMediaClassAudioSink | kMediaClassAudioSource | kMediaClassStreamOutputAudio | kMediaClassStreamInputAudio;

/// Return the bitmask bit for a tagged media class, or 0 for `Unknown`.
[[nodiscard]] constexpr PwMediaClassMask mediaClassBit(PwMediaClass mediaClass) noexcept
{
    switch (mediaClass) {
    case PwMediaClass::AudioSink:
        return kMediaClassAudioSink;
    case PwMediaClass::AudioSource:
        return kMediaClassAudioSource;
    case PwMediaClass::StreamOutputAudio:
        return kMediaClassStreamOutputAudio;
    case PwMediaClass::StreamInputAudio:
        return kMediaClassStreamInputAudio;
    case PwMediaClass::Unknown:
        return kMediaClassNone;
    }
    return kMediaClassNone;
}

/// Return true if `mediaClass` is one of the four audio mixer classes.
[[nodiscard]] constexpr bool isAudioMediaClass(PwMediaClass mediaClass) noexcept
{
    return mediaClass != PwMediaClass::Unknown;
}

/// Return true if `mediaClass` is an endpoint class that can be a PipeWire default.
[[nodiscard]] constexpr bool isDefaultableEndpointClass(PwMediaClass mediaClass) noexcept
{
    return mediaClass == PwMediaClass::AudioSink || mediaClass == PwMediaClass::AudioSource;
}

/// Parse a PipeWire `media.class` string into a tagged `PwMediaClass`.
[[nodiscard]] PHOSPHORSERVICEPIPEWIRE_EXPORT PwMediaClass mediaClassFromString(QStringView value) noexcept;

/// Parse a NUL-terminated UTF-8 PipeWire `media.class` value without allocating.
[[nodiscard]] PHOSPHORSERVICEPIPEWIRE_EXPORT PwMediaClass mediaClassFromUtf8(const char* value) noexcept;

/// Return the canonical PipeWire `media.class` string for a tagged class.
[[nodiscard]] PHOSPHORSERVICEPIPEWIRE_EXPORT QString mediaClassToString(PwMediaClass mediaClass);

/// Generational handle identifying a node slot in `PipeWireStore`.
struct PwNodeHandle
{
    uint32_t index = 0;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return generation != 0;
    }

    constexpr bool operator==(const PwNodeHandle&) const noexcept = default;
};

/// Hot per-node state flags packed into one byte.
enum PwNodeFlag : uint8_t {
    PwNodeFlagNone = 0u,
    PwNodeFlagMuted = 1u << 0,
    PwNodeFlagRunning = 1u << 1,
    PwNodeFlagCanMove = 1u << 2,
    PwNodeFlagHasTarget = 1u << 3,
};

/// Narrow change mask returned by `PipeWireStore` mutators.
enum PwNodeChangeFlag : uint8_t {
    PwNodeChangeNone = 0u,
    PwNodeChangeInfo = 1u << 0,
    PwNodeChangeProps = 1u << 1,
    PwNodeChangeDisplay = 1u << 2,
    PwNodeChangeDefaultKey = 1u << 3,
};

using PwNodeChangeMask = uint8_t;

/// Contiguous hot data for one PipeWire audio node.
struct PwNodeHot
{
    uint32_t pwId = 0;
    uint32_t channelCount = 0;
    PwMediaClass mediaClass = PwMediaClass::Unknown;
    uint8_t flags = PwNodeFlagCanMove;
    uint16_t reserved = 0;

    [[nodiscard]] constexpr bool muted() const noexcept
    {
        return (flags & PwNodeFlagMuted) != 0;
    }

    [[nodiscard]] constexpr bool running() const noexcept
    {
        return (flags & PwNodeFlagRunning) != 0;
    }

    [[nodiscard]] constexpr bool canMove() const noexcept
    {
        return (flags & PwNodeFlagCanMove) != 0;
    }

    [[nodiscard]] constexpr bool hasTarget() const noexcept
    {
        return (flags & PwNodeFlagHasTarget) != 0;
    }
};

static_assert(sizeof(PwNodeHot) == 12);

/// Cold strings, pre-extracted metadata, and channel volumes for one node.
struct PwNodeCold
{
    QString mediaClassString;
    QString name;
    QString nick;
    QString description;
    QString displayName;
    QString mediaName;
    QString applicationName;
    QString iconName;
    QString serial;
    QString target;
    QString effectiveTarget;
    QList<qreal> volumes;
    /// The last `volumes` with a channel that is not 0. Their ratio is the
    /// balance, which a volume of 0 does not have.
    QList<qreal> balance;
    QHash<QString, QString> properties;
};

/// QObject-free, libpipewire-free data-oriented store for PipeWire mixer state.
///
/// Nodes live in dense hot and cold arrays addressed by generational
/// `PwNodeHandle` values. Queries scan contiguous memory into caller-owned
/// `std::pmr` buffers with zero heap allocations in steady state.
class PHOSPHORSERVICEPIPEWIRE_EXPORT PipeWireStore
{
public:
    static constexpr uint32_t kInvalidDense = UINT32_MAX;

    PipeWireStore() = default;

    /// Add a node for PipeWire global `pwId`. Returns an invalid handle if `pwId` already exists.
    [[nodiscard]] PwNodeHandle addNode(quint32 pwId, const QString& mediaClass);

    /// Remove a live node handle. Returns false if `handle` is stale or invalid.
    bool removeNode(PwNodeHandle handle);

    /// Clear all nodes, pending targets, and default names.
    void clear();

    /// Clear all live nodes and pending targets while preserving default names.
    void clearNodes();

    /// Update node properties and pre-extracted display/metadata fields.
    [[nodiscard]] PwNodeChangeMask updateInfo(PwNodeHandle handle, QHash<QString, QString> props);

    /// Update channel count, linear channel volumes, and mute flag.
    [[nodiscard]] PwNodeChangeMask updateProps(PwNodeHandle handle, int channelCount, QList<qreal> volumes, bool muted);

    /// Update the node's running flag.
    [[nodiscard]] PwNodeChangeMask updateRunning(PwNodeHandle handle, bool running);

    /// Update the explicit WirePlumber target override for `handle`.
    [[nodiscard]] PwNodeChangeMask updateTarget(PwNodeHandle handle, const QString& target, bool present);

    /// Record or clear a target override keyed by PipeWire global `pwId`.
    /// If the node is already present, applies it immediately and returns the change mask and handle.
    [[nodiscard]] PwNodeChangeMask setPendingOrLiveTarget(quint32 pwId, const QString& target, bool present,
                                                          PwNodeHandle* outHandle = nullptr);

    /// Return true and fill `outTarget` if a pending target override exists for `pwId`.
    [[nodiscard]] bool takePendingTarget(quint32 pwId, QString& outTarget);

    /// Return true if a pending target override is stored for `pwId`.
    [[nodiscard]] bool pendingTarget(quint32 pwId, QString& outTarget) const;

    /// Clear all target overrides on pending and live nodes, appending changed live handles to `outChanged`.
    void clearAllTargets(std::pmr::vector<PwNodeHandle>& outChanged);

    /// Update the runtime default sink name. Returns true if the value changed.
    [[nodiscard]] bool setDefaultSinkName(QString name);

    /// Update the runtime default source name. Returns true if the value changed.
    [[nodiscard]] bool setDefaultSourceName(QString name);

    [[nodiscard]] const QString& defaultSinkName() const noexcept
    {
        return m_defaultSinkName;
    }

    [[nodiscard]] const QString& defaultSourceName() const noexcept
    {
        return m_defaultSourceName;
    }

    /// Return true if `handle` points to a currently live node.
    [[nodiscard]] bool contains(PwNodeHandle handle) const noexcept;

    /// Look up the live handle for a PipeWire global `pwId`.
    [[nodiscard]] PwNodeHandle findByPwId(quint32 pwId) const noexcept;

    /// Return the hot record for `handle`, or nullptr if stale.
    [[nodiscard]] const PwNodeHot* hot(PwNodeHandle handle) const noexcept;

    /// Return the cold record for `handle`, or nullptr if stale.
    [[nodiscard]] const PwNodeCold* cold(PwNodeHandle handle) const noexcept;

    /// Resolve the lowest-id `Audio/Sink` node matching `defaultSinkName`.
    [[nodiscard]] PwNodeHandle resolveDefaultSink() const noexcept;

    /// Resolve the lowest-id `Audio/Source` node matching `defaultSourceName`.
    [[nodiscard]] PwNodeHandle resolveDefaultSource() const noexcept;

    /// Find the `object.serial` of the first `Audio/Sink` matching `nodeName`, or empty if absent.
    [[nodiscard]] QString findSinkSerialByName(QStringView nodeName) const;

    /// Append handles whose media class matches `mask` or any entry in `customClasses`.
    void queryByMediaClasses(PwMediaClassMask mask, std::span<const QString> customClasses,
                             std::pmr::vector<PwNodeHandle>& out) const;

    /// Append all live node handles in dense storage order.
    void queryAll(std::pmr::vector<PwNodeHandle>& out) const;

    [[nodiscard]] std::size_t count() const noexcept
    {
        return m_denseHandles.size();
    }

    [[nodiscard]] std::size_t slotCount() const noexcept
    {
        return m_generations.size();
    }

    [[nodiscard]] bool isEmpty() const noexcept
    {
        return m_denseHandles.empty();
    }

    [[nodiscard]] std::span<const PwNodeHandle> denseHandles() const noexcept
    {
        return m_denseHandles;
    }

    [[nodiscard]] std::span<const PwNodeHot> denseHot() const noexcept
    {
        return m_hot;
    }

    [[nodiscard]] std::span<const PwNodeCold> denseCold() const noexcept
    {
        return m_cold;
    }

private:
    [[nodiscard]] uint32_t denseIndex(PwNodeHandle handle) const noexcept;
    [[nodiscard]] PwNodeHandle resolveDefaultForClass(PwMediaClass targetClass, QStringView targetName) const noexcept;

    std::vector<uint32_t> m_generations;
    std::vector<uint32_t> m_slotToDense;
    std::vector<uint32_t> m_freeList;

    std::vector<PwNodeHandle> m_denseHandles;
    std::vector<PwNodeHot> m_hot;
    std::vector<PwNodeCold> m_cold;

    QHash<quint32, uint32_t> m_idToSlot;
    QHash<quint32, QString> m_pendingTargets;

    QString m_defaultSinkName;
    QString m_defaultSourceName;
};

} // namespace PhosphorServicePipeWire
