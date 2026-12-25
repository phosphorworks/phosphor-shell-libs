// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceMpris/MprisStore.h>

#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QHashFunctions>
#include <QUrl>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace PhosphorServiceMpris {

namespace {

constexpr QLatin1String kMprisPrefix("org.mpris.MediaPlayer2.");
constexpr std::array<uint16_t, 3> kArtRetryThresholdsMs = {500, 1500, 3000};
constexpr uint8_t kArtRetryDoneStage = static_cast<uint8_t>(kArtRetryThresholdsMs.size());

[[nodiscard]] QVariantMap demarshallMetadata(const QVariant& var)
{
    if (var.typeId() == QMetaType::QVariantMap)
        return var.toMap();
    if (var.canConvert<QDBusArgument>())
        return qdbus_cast<QVariantMap>(var.value<QDBusArgument>());
    if (var.canConvert<QDBusVariant>()) {
        const QVariant inner = var.value<QDBusVariant>().variant();
        if (inner.canConvert<QDBusArgument>())
            return qdbus_cast<QVariantMap>(inner.value<QDBusArgument>());
        if (inner.typeId() == QMetaType::QVariantMap)
            return inner.toMap();
    }
    return qdbus_cast<QVariantMap>(var);
}

[[nodiscard]] QString metaString(const QVariant& val)
{
    if (val.canConvert<QDBusVariant>())
        return val.value<QDBusVariant>().variant().toString();
    return val.toString();
}

[[nodiscard]] QString metaObjectPath(const QVariant& val)
{
    QVariant inner = val;
    if (inner.canConvert<QDBusVariant>())
        inner = inner.value<QDBusVariant>().variant();
    if (inner.canConvert<QDBusObjectPath>())
        return inner.value<QDBusObjectPath>().path();
    return inner.toString();
}

/// Whether SetPosition takes @p id: a D-Bus object path of a track. Some players
/// have another text in it.
[[nodiscard]] bool isTrackId(QStringView id)
{
    if (id.size() < 2 || !id.startsWith(u'/') || id.endsWith(u'/') || id.contains(QLatin1String("//"))
        || id == QLatin1String("/org/mpris/MediaPlayer2/TrackList/NoTrack"))
        return false;
    return std::ranges::all_of(id, [](QChar c) {
        return c == u'/' || c == u'_' || (c.unicode() < 128 && c.isLetterOrNumber());
    });
}

[[nodiscard]] int64_t metaInt64(const QVariant& val)
{
    if (val.canConvert<QDBusVariant>())
        return val.value<QDBusVariant>().variant().toLongLong();
    return val.toLongLong();
}

[[nodiscard]] QString joinArtistVariantList(const QVariantList& items)
{
    if (items.isEmpty())
        return {};
    if (items.size() == 1)
        return items.first().toString();
    QStringList parts;
    parts.reserve(items.size());
    for (const QVariant& v : items)
        parts.append(v.toString());
    return parts.join(QLatin1String(", "));
}

[[nodiscard]] QString joinArtistStringList(const QStringList& items)
{
    if (items.isEmpty())
        return {};
    if (items.size() == 1)
        return items.first();
    return items.join(QLatin1String(", "));
}

[[nodiscard]] QString extractArtist(const QVariant& artistVar)
{
    if (artistVar.canConvert<QDBusVariant>()) {
        const QVariant inner = artistVar.value<QDBusVariant>().variant();
        if (inner.typeId() == QMetaType::QStringList)
            return joinArtistStringList(inner.toStringList());
        if (inner.typeId() == QMetaType::QVariantList)
            return joinArtistVariantList(inner.toList());
        if (inner.canConvert<QDBusArgument>())
            return joinArtistStringList(qdbus_cast<QStringList>(inner.value<QDBusArgument>()));
        return inner.toString();
    }
    if (artistVar.typeId() == QMetaType::QStringList)
        return joinArtistStringList(artistVar.toStringList());
    if (artistVar.typeId() == QMetaType::QVariantList)
        return joinArtistVariantList(artistVar.toList());
    if (artistVar.canConvert<QDBusArgument>())
        return joinArtistStringList(qdbus_cast<QStringList>(artistVar.value<QDBusArgument>()));
    return artistVar.toString();
}

bool setFlagBit(uint16_t& flags, uint16_t mask, bool enabled) noexcept
{
    const bool wasEnabled = (flags & mask) != 0;
    if (wasEnabled == enabled)
        return false;
    if (enabled)
        flags = static_cast<uint16_t>(flags | mask);
    else
        flags = static_cast<uint16_t>(flags & ~mask);
    return true;
}

} // namespace

MprisStore::MprisStore(MprisStore&& other) noexcept
    : m_slots(std::move(other.m_slots))
    , m_freeSlots(std::move(other.m_freeSlots))
    , m_handles(std::move(other.m_handles))
    , m_serviceHashes(std::move(other.m_serviceHashes))
    , m_ownerHashes(std::move(other.m_ownerHashes))
    , m_positionUs(std::move(other.m_positionUs))
    , m_lengthUs(std::move(other.m_lengthUs))
    , m_volume(std::move(other.m_volume))
    , m_rate(std::move(other.m_rate))
    , m_playbackState(std::move(other.m_playbackState))
    , m_loopState(std::move(other.m_loopState))
    , m_flags(std::move(other.m_flags))
    , m_positionTickCount(std::move(other.m_positionTickCount))
    , m_artRetryStage(std::move(other.m_artRetryStage))
    , m_artRetryElapsedMs(std::move(other.m_artRetryElapsedMs))
    , m_cold(std::move(other.m_cold))
    , m_order(std::move(other.m_order))
    , m_playingCount(std::exchange(other.m_playingCount, 0))
    , m_artRetryPendingCount(std::exchange(other.m_artRetryPendingCount, 0))
{
}

MprisStore& MprisStore::operator=(MprisStore&& other) noexcept
{
    if (this == &other)
        return *this;
    m_slots = std::move(other.m_slots);
    m_freeSlots = std::move(other.m_freeSlots);
    m_handles = std::move(other.m_handles);
    m_serviceHashes = std::move(other.m_serviceHashes);
    m_ownerHashes = std::move(other.m_ownerHashes);
    m_positionUs = std::move(other.m_positionUs);
    m_lengthUs = std::move(other.m_lengthUs);
    m_volume = std::move(other.m_volume);
    m_rate = std::move(other.m_rate);
    m_playbackState = std::move(other.m_playbackState);
    m_loopState = std::move(other.m_loopState);
    m_flags = std::move(other.m_flags);
    m_positionTickCount = std::move(other.m_positionTickCount);
    m_artRetryStage = std::move(other.m_artRetryStage);
    m_artRetryElapsedMs = std::move(other.m_artRetryElapsedMs);
    m_cold = std::move(other.m_cold);
    m_order = std::move(other.m_order);
    m_playingCount = std::exchange(other.m_playingCount, 0);
    m_artRetryPendingCount = std::exchange(other.m_artRetryPendingCount, 0);
    return *this;
}

void MprisStore::reserve(uint32_t capacity)
{
    m_slots.reserve(capacity);
    m_freeSlots.reserve(capacity);
    m_handles.reserve(capacity);
    m_serviceHashes.reserve(capacity);
    m_ownerHashes.reserve(capacity);
    m_positionUs.reserve(capacity);
    m_lengthUs.reserve(capacity);
    m_volume.reserve(capacity);
    m_rate.reserve(capacity);
    m_playbackState.reserve(capacity);
    m_loopState.reserve(capacity);
    m_flags.reserve(capacity);
    m_positionTickCount.reserve(capacity);
    m_artRetryStage.reserve(capacity);
    m_artRetryElapsedMs.reserve(capacity);
    m_cold.reserve(capacity);
    m_order.reserve(capacity);
}

uint32_t MprisStore::count() const noexcept
{
    return static_cast<uint32_t>(m_order.size());
}

bool MprisStore::isEmpty() const noexcept
{
    return m_order.empty();
}

uint32_t MprisStore::playingCount() const noexcept
{
    return m_playingCount;
}

uint32_t MprisStore::artRetryPendingCount() const noexcept
{
    return m_artRetryPendingCount;
}

bool MprisStore::isAlive(MprisPlayerHandle handle) const noexcept
{
    return resolveAliveDense(handle) != MprisPlayerHandle::kInvalidIndex;
}

const std::vector<MprisPlayerHandle>& MprisStore::ordered() const noexcept
{
    return m_order;
}

MprisPlayerHandle MprisStore::handleAtRow(uint32_t row) const noexcept
{
    if (row >= m_order.size())
        return {};
    return m_order[row];
}

uint32_t MprisStore::rowOf(MprisPlayerHandle handle) const noexcept
{
    if (!isAlive(handle))
        return MprisPlayerHandle::kInvalidIndex;
    const auto it = std::find(m_order.cbegin(), m_order.cend(), handle);
    if (it == m_order.cend())
        return MprisPlayerHandle::kInvalidIndex;
    return static_cast<uint32_t>(it - m_order.cbegin());
}

bool MprisStore::isValidServiceName(const QString& service) noexcept
{
    return service.startsWith(kMprisPrefix) && service.size() > kMprisPrefix.size();
}

bool MprisStore::isAllowedArtUrl(const QString& url)
{
    // Fast prefix check avoids QUrlPrivate allocation for empty strings and disallowed schemes.
    if (!url.startsWith(QLatin1String("http:"), Qt::CaseInsensitive)
        && !url.startsWith(QLatin1String("https:"), Qt::CaseInsensitive)
        && !url.startsWith(QLatin1String("file:"), Qt::CaseInsensitive)) {
        return false;
    }
    const QUrl parsed(url);
    if (!parsed.isValid())
        return false;
    const QString scheme = parsed.scheme().toLower();
    return scheme == QLatin1String("file") || scheme == QLatin1String("http") || scheme == QLatin1String("https");
}

void MprisStore::ensureInsertCapacity()
{
    const std::size_t denseSize = m_handles.size();
    if (denseSize == m_handles.capacity() || denseSize == m_serviceHashes.capacity()
        || denseSize == m_ownerHashes.capacity() || denseSize == m_positionUs.capacity()
        || denseSize == m_lengthUs.capacity() || denseSize == m_volume.capacity() || denseSize == m_rate.capacity()
        || denseSize == m_playbackState.capacity() || denseSize == m_loopState.capacity()
        || denseSize == m_flags.capacity() || denseSize == m_positionTickCount.capacity()
        || denseSize == m_artRetryStage.capacity() || denseSize == m_artRetryElapsedMs.capacity()
        || denseSize == m_cold.capacity()) {
        const std::size_t nextCap = std::max<std::size_t>(16, std::max(denseSize + 1, m_handles.capacity() * 2));
        m_handles.reserve(nextCap);
        m_serviceHashes.reserve(nextCap);
        m_ownerHashes.reserve(nextCap);
        m_positionUs.reserve(nextCap);
        m_lengthUs.reserve(nextCap);
        m_volume.reserve(nextCap);
        m_rate.reserve(nextCap);
        m_playbackState.reserve(nextCap);
        m_loopState.reserve(nextCap);
        m_flags.reserve(nextCap);
        m_positionTickCount.reserve(nextCap);
        m_artRetryStage.reserve(nextCap);
        m_artRetryElapsedMs.reserve(nextCap);
        m_cold.reserve(nextCap);
    }

    if (m_order.size() == m_order.capacity()) {
        const std::size_t nextOrder = std::max<std::size_t>(16, std::max(m_order.size() + 1, m_order.capacity() * 2));
        m_order.reserve(nextOrder);
    }

    if (m_freeSlots.empty() && m_slots.size() == m_slots.capacity()) {
        const std::size_t nextSlots = std::max<std::size_t>(16, std::max(m_slots.size() + 1, m_slots.capacity() * 2));
        m_slots.reserve(nextSlots);
        m_freeSlots.reserve(nextSlots);
    } else if (m_freeSlots.capacity() < m_slots.size() + (m_freeSlots.empty() ? 1 : 0)) {
        m_freeSlots.reserve(std::max(m_slots.capacity(), m_slots.size() + 1));
    }
}

MprisPlayerHandle MprisStore::allocateSlot(uint32_t denseIndex) noexcept
{
    if (!m_freeSlots.empty()) {
        const uint32_t slotIndex = m_freeSlots.back();
        m_freeSlots.pop_back();
        Slot& slot = m_slots[slotIndex];
        slot.denseIndex = denseIndex;
        slot.state = SlotAlive;
        return MprisPlayerHandle{slotIndex, slot.generation};
    }

    const uint32_t slotIndex = static_cast<uint32_t>(m_slots.size());
    m_slots.push_back(Slot{1, denseIndex, SlotAlive});
    return MprisPlayerHandle{slotIndex, 1};
}

MprisPlayerHandle MprisStore::addPlayer(const QString& serviceName, const QString& busOwner)
{
    if (!isValidServiceName(serviceName))
        return {};
    if (findByService(serviceName).isValid())
        return {};

    ensureInsertCapacity();

    const uint32_t dense = static_cast<uint32_t>(m_handles.size());
    const MprisPlayerHandle handle = allocateSlot(dense);

    m_handles.push_back(handle);
    m_serviceHashes.push_back(qHash(serviceName));
    m_ownerHashes.push_back(busOwner.isEmpty() ? 0u : qHash(busOwner));
    m_positionUs.push_back(0);
    m_lengthUs.push_back(0);
    m_volume.push_back(0.0);
    m_rate.push_back(1.0);
    m_playbackState.push_back(static_cast<uint8_t>(MprisPlaybackState::Stopped));
    m_loopState.push_back(static_cast<uint8_t>(MprisLoopState::LoopNone));
    m_flags.push_back(static_cast<uint16_t>(MprisCapNone));
    m_positionTickCount.push_back(0);
    m_artRetryStage.push_back(0);
    m_artRetryElapsedMs.push_back(0);
    m_cold.push_back(MprisPlayerCold{serviceName, busOwner, {}, {}, {}, {}, {}, {}, {}});
    m_order.push_back(handle);

    ++m_artRetryPendingCount;
    return handle;
}

void MprisStore::removeDense(uint32_t denseIndex) noexcept
{
    const MprisPlayerHandle handle = m_handles[denseIndex];
    if (m_playbackState[denseIndex] == static_cast<uint8_t>(MprisPlaybackState::Playing) && m_playingCount > 0)
        --m_playingCount;
    if (m_artRetryStage[denseIndex] < kArtRetryDoneStage && m_artRetryPendingCount > 0)
        --m_artRetryPendingCount;

    const uint32_t last = static_cast<uint32_t>(m_handles.size() - 1);
    if (denseIndex != last) {
        const MprisPlayerHandle movedHandle = m_handles[last];
        m_handles[denseIndex] = movedHandle;
        m_serviceHashes[denseIndex] = m_serviceHashes[last];
        m_ownerHashes[denseIndex] = m_ownerHashes[last];
        m_positionUs[denseIndex] = m_positionUs[last];
        m_lengthUs[denseIndex] = m_lengthUs[last];
        m_volume[denseIndex] = m_volume[last];
        m_rate[denseIndex] = m_rate[last];
        m_playbackState[denseIndex] = m_playbackState[last];
        m_loopState[denseIndex] = m_loopState[last];
        m_flags[denseIndex] = m_flags[last];
        m_positionTickCount[denseIndex] = m_positionTickCount[last];
        m_artRetryStage[denseIndex] = m_artRetryStage[last];
        m_artRetryElapsedMs[denseIndex] = m_artRetryElapsedMs[last];
        m_cold[denseIndex] = std::move(m_cold[last]);
        m_slots[movedHandle.index].denseIndex = denseIndex;
    }

    m_handles.pop_back();
    m_serviceHashes.pop_back();
    m_ownerHashes.pop_back();
    m_positionUs.pop_back();
    m_lengthUs.pop_back();
    m_volume.pop_back();
    m_rate.pop_back();
    m_playbackState.pop_back();
    m_loopState.pop_back();
    m_flags.pop_back();
    m_positionTickCount.pop_back();
    m_artRetryStage.pop_back();
    m_artRetryElapsedMs.pop_back();
    m_cold.pop_back();

    Slot& slot = m_slots[handle.index];
    ++slot.generation;
    if (slot.generation == 0)
        slot.generation = 1;
    slot.denseIndex = MprisPlayerHandle::kInvalidIndex;
    slot.state = SlotFree;
    m_freeSlots.push_back(handle.index);
}

bool MprisStore::removePlayer(MprisPlayerHandle handle) noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return false;

    const auto it = std::find(m_order.begin(), m_order.end(), handle);
    if (it != m_order.end())
        m_order.erase(it);

    removeDense(dense);
    return true;
}

void MprisStore::clear() noexcept
{
    for (const MprisPlayerHandle handle : m_handles) {
        Slot& slot = m_slots[handle.index];
        ++slot.generation;
        if (slot.generation == 0)
            slot.generation = 1;
        slot.denseIndex = MprisPlayerHandle::kInvalidIndex;
        slot.state = SlotFree;
        m_freeSlots.push_back(handle.index);
    }
    m_handles.clear();
    m_serviceHashes.clear();
    m_ownerHashes.clear();
    m_positionUs.clear();
    m_lengthUs.clear();
    m_volume.clear();
    m_rate.clear();
    m_playbackState.clear();
    m_loopState.clear();
    m_flags.clear();
    m_positionTickCount.clear();
    m_artRetryStage.clear();
    m_artRetryElapsedMs.clear();
    m_cold.clear();
    m_order.clear();
    m_playingCount = 0;
    m_artRetryPendingCount = 0;
}

MprisPlayerHandle MprisStore::findByService(const QString& serviceName) const noexcept
{
    if (m_handles.empty() || serviceName.isEmpty())
        return {};
    const std::size_t h = qHash(serviceName);
    const std::size_t n = m_handles.size();
    for (std::size_t i = 0; i < n; ++i) {
        if (m_serviceHashes[i] == h && m_cold[i].serviceName == serviceName)
            return m_handles[i];
    }
    return {};
}

void MprisStore::collectByBusOwner(const QString& busOwner, std::pmr::vector<MprisPlayerHandle>& out) const
{
    out.clear();
    if (m_handles.empty() || busOwner.isEmpty())
        return;

    const std::size_t h = qHash(busOwner);
    const std::size_t n = m_handles.size();
    out.reserve(std::min<std::size_t>(n, 4));
    for (std::size_t i = 0; i < n; ++i) {
        if (m_ownerHashes[i] == h && m_cold[i].busOwner == busOwner)
            out.push_back(m_handles[i]);
    }
}

bool MprisStore::setBusOwner(MprisPlayerHandle handle, const QString& busOwner)
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return false;
    m_cold[dense].busOwner = busOwner;
    m_ownerHashes[dense] = busOwner.isEmpty() ? 0u : qHash(busOwner);
    return true;
}

MprisChangeFlags MprisStore::applyRoot(MprisPlayerHandle handle, const QVariantMap& props)
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex || props.isEmpty())
        return MprisChangeNone;

    MprisChangeFlags changes = MprisChangeNone;
    MprisPlayerCold& cold = m_cold[dense];
    for (auto it = props.cbegin(); it != props.cend(); ++it) {
        const QString& key = it.key();
        if (key == QLatin1String("Identity")) {
            QString val = it.value().toString();
            if (val.size() > kMaxStringChars)
                val.truncate(kMaxStringChars);
            if (cold.identity != val) {
                cold.identity = std::move(val);
                changes |= MprisChangeIdentity;
            }
        } else if (key == QLatin1String("DesktopEntry")) {
            QString val = it.value().toString();
            if (val.size() > kMaxStringChars)
                val.truncate(kMaxStringChars);
            if (cold.desktopEntry != val) {
                cold.desktopEntry = std::move(val);
                changes |= MprisChangeDesktopEntry;
            }
        }
    }
    return changes;
}

void MprisStore::completeArtRetryAtDense(uint32_t dense) noexcept
{
    if (m_artRetryStage[dense] < kArtRetryDoneStage) {
        m_artRetryStage[dense] = kArtRetryDoneStage;
        if (m_artRetryPendingCount > 0)
            --m_artRetryPendingCount;
    }
}

bool MprisStore::applyMetadataAtDense(uint32_t dense, const QVariantMap& meta)
{
    // The metadata is always of the whole track, so an ID that is not in it is gone.
    uint16_t& flags = m_flags[dense];
    setFlagBit(flags, MprisCapHasTrackId, isTrackId(metaObjectPath(meta.value(QStringLiteral("mpris:trackid")))));
    if (meta.isEmpty())
        return false;

    bool changed = false;
    MprisPlayerCold& cold = m_cold[dense];

    // Check mpris:trackid first so stale fields clear before applying the new track's values.
    const auto trackIt = meta.constFind(QStringLiteral("mpris:trackid"));
    if (trackIt != meta.cend()) {
        QString id = metaObjectPath(trackIt.value());
        if (cold.trackId != id) {
            cold.trackId = std::move(id);
            flags = static_cast<uint16_t>(flags & ~MprisFlagArtUrlResolved);
            auto clearIfNonEmpty = [&changed](QString& field) {
                if (!field.isEmpty()) {
                    field.clear();
                    changed = true;
                }
            };
            clearIfNonEmpty(cold.trackArtUrl);
            clearIfNonEmpty(cold.trackTitle);
            clearIfNonEmpty(cold.trackArtist);
            clearIfNonEmpty(cold.trackAlbum);
            if (m_lengthUs[dense] != 0) {
                m_lengthUs[dense] = 0;
                changed = true;
            }
        }
    }

    for (auto it = meta.cbegin(); it != meta.cend(); ++it) {
        const QString& key = it.key();
        if (key == QLatin1String("xesam:title")) {
            QString s = metaString(it.value());
            if (s.size() > kMaxStringChars)
                s.truncate(kMaxStringChars);
            if (cold.trackTitle != s) {
                cold.trackTitle = std::move(s);
                changed = true;
            }
        } else if (key == QLatin1String("xesam:album")) {
            QString s = metaString(it.value());
            if (s.size() > kMaxStringChars)
                s.truncate(kMaxStringChars);
            if (cold.trackAlbum != s) {
                cold.trackAlbum = std::move(s);
                changed = true;
            }
        } else if (key == QLatin1String("mpris:artUrl")) {
            // Pin the first non-empty allowed URL for this trackid.
            if ((flags & MprisFlagArtUrlResolved) == 0 || cold.trackArtUrl.isEmpty()) {
                QString s = metaString(it.value());
                if (s.size() > kMaxStringChars)
                    s.truncate(kMaxStringChars);
                const bool allowed = !s.isEmpty() && isAllowedArtUrl(s);
                if (cold.trackArtUrl.isEmpty() && allowed) {
                    cold.trackArtUrl = std::move(s);
                    flags = static_cast<uint16_t>(flags | MprisFlagArtUrlResolved);
                    completeArtRetryAtDense(dense);
                    changed = true;
                } else if (!allowed) {
                    flags = static_cast<uint16_t>(flags | MprisFlagArtUrlResolved);
                    completeArtRetryAtDense(dense);
                }
            }
        } else if (key == QLatin1String("xesam:artist")) {
            QString artistStr = extractArtist(it.value());
            if (artistStr.size() > kMaxStringChars)
                artistStr.truncate(kMaxStringChars);
            if (cold.trackArtist != artistStr) {
                cold.trackArtist = std::move(artistStr);
                changed = true;
            }
        } else if (key == QLatin1String("mpris:length")) {
            const int64_t newLength = metaInt64(it.value());
            if (m_lengthUs[dense] != newLength) {
                m_lengthUs[dense] = newLength;
                changed = true;
            }
        }
    }

    return changed;
}

bool MprisStore::applyMetadata(MprisPlayerHandle handle, const QVariantMap& meta)
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return false;
    return applyMetadataAtDense(dense, meta);
}

MprisChangeFlags MprisStore::applyPlayer(MprisPlayerHandle handle, const QVariantMap& props, bool fromGetAll)
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex || (props.isEmpty() && !fromGetAll))
        return MprisChangeNone;

    MprisChangeFlags changes = MprisChangeNone;
    uint16_t& flags = m_flags[dense];
    if (fromGetAll) {
        // These are all the properties that the player has. The others go back to
        // their first values, also a volume that was set but refused.
        flags = static_cast<uint16_t>(
            flags & ~(MprisCapHasVolume | MprisCapHasShuffle | MprisCapHasLoopStatus | MprisCapHasTrackId));
        if (!props.contains(QStringLiteral("Volume")) && m_volume[dense] != 0.0) {
            m_volume[dense] = 0.0;
            changes |= MprisChangeVolume;
        }
        if (!props.contains(QStringLiteral("Shuffle")) && setFlagBit(flags, MprisCapShuffle, false))
            changes |= MprisChangeShuffle;
        const auto noLoop = static_cast<uint8_t>(MprisLoopState::LoopNone);
        if (!props.contains(QStringLiteral("LoopStatus")) && m_loopState[dense] != noLoop) {
            m_loopState[dense] = noLoop;
            changes |= MprisChangeLoopState;
        }
    }

    for (auto it = props.cbegin(); it != props.cend(); ++it) {
        const QString& key = it.key();
        const QVariant& val = it.value();

        if (key == QLatin1String("PlaybackStatus")) {
            const QString s = val.toString();
            uint8_t nextState = static_cast<uint8_t>(MprisPlaybackState::Stopped);
            if (s == QLatin1String("Playing"))
                nextState = static_cast<uint8_t>(MprisPlaybackState::Playing);
            else if (s == QLatin1String("Paused"))
                nextState = static_cast<uint8_t>(MprisPlaybackState::Paused);
            const uint8_t prevState = m_playbackState[dense];
            if (prevState != nextState) {
                if (prevState == static_cast<uint8_t>(MprisPlaybackState::Playing) && m_playingCount > 0)
                    --m_playingCount;
                if (nextState == static_cast<uint8_t>(MprisPlaybackState::Playing)) {
                    ++m_playingCount;
                    m_positionTickCount[dense] = 0;
                }
                m_playbackState[dense] = nextState;
                changes |= MprisChangePlaybackState;
            }
        } else if (key == QLatin1String("Metadata")) {
            if (applyMetadataAtDense(dense, demarshallMetadata(val)))
                changes |= MprisChangeMetadata;
        } else if (key == QLatin1String("Volume")) {
            setFlagBit(flags, MprisCapHasVolume, true);
            const double v = val.toDouble();
            if (std::isfinite(v)) {
                const double clamped = std::clamp(v, 0.0, 1.0);
                if (!qFuzzyCompare(m_volume[dense] + 1.0, clamped + 1.0)) {
                    m_volume[dense] = clamped;
                    changes |= MprisChangeVolume;
                }
            }
        } else if (key == QLatin1String("Rate")) {
            const double r = val.toDouble();
            if (std::isfinite(r)) {
                const double clamped = std::clamp(r, -kMaxRate, kMaxRate);
                if (!qFuzzyCompare(m_rate[dense] + 1.0, clamped + 1.0)) {
                    m_rate[dense] = clamped;
                    changes |= MprisChangeRate;
                }
            }
        } else if (key == QLatin1String("Shuffle")) {
            setFlagBit(flags, MprisCapHasShuffle, true);
            if (setFlagBit(flags, MprisCapShuffle, val.toBool()))
                changes |= MprisChangeShuffle;
        } else if (key == QLatin1String("LoopStatus")) {
            setFlagBit(flags, MprisCapHasLoopStatus, true);
            const QString ls = val.toString();
            uint8_t nextLoop = static_cast<uint8_t>(MprisLoopState::LoopNone);
            if (ls == QLatin1String("Track"))
                nextLoop = static_cast<uint8_t>(MprisLoopState::LoopTrack);
            else if (ls == QLatin1String("Playlist"))
                nextLoop = static_cast<uint8_t>(MprisLoopState::LoopPlaylist);
            if (m_loopState[dense] != nextLoop) {
                m_loopState[dense] = nextLoop;
                changes |= MprisChangeLoopState;
            }
        } else if (key == QLatin1String("CanPlay")) {
            if (setFlagBit(flags, MprisCapCanPlay, val.toBool()))
                changes |= MprisChangeCanPlay;
        } else if (key == QLatin1String("CanPause")) {
            if (setFlagBit(flags, MprisCapCanPause, val.toBool()))
                changes |= MprisChangeCanPause;
        } else if (key == QLatin1String("CanSeek")) {
            if (setFlagBit(flags, MprisCapCanSeek, val.toBool()))
                changes |= MprisChangeCanSeek;
        } else if (key == QLatin1String("CanGoNext")) {
            if (setFlagBit(flags, MprisCapCanGoNext, val.toBool()))
                changes |= MprisChangeCanGoNext;
        } else if (key == QLatin1String("CanGoPrevious")) {
            if (setFlagBit(flags, MprisCapCanGoPrevious, val.toBool()))
                changes |= MprisChangeCanGoPrevious;
        } else if (key == QLatin1String("CanControl")) {
            if (setFlagBit(flags, MprisCapCanControl, val.toBool()))
                changes |= MprisChangeCanControl;
        } else if (fromGetAll && key == QLatin1String("Position")) {
            const int64_t newPos = val.toLongLong();
            if (m_positionUs[dense] != newPos) {
                m_positionUs[dense] = newPos;
                changes |= MprisChangePosition;
            }
        }
    }

    return changes;
}

bool MprisStore::applyPosition(MprisPlayerHandle handle, int64_t posUs) noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return false;
    if (m_positionUs[dense] == posUs)
        return false;
    m_positionUs[dense] = posUs;
    return true;
}

bool MprisStore::applySeeked(MprisPlayerHandle handle, int64_t posUs) noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return false;
    m_positionUs[dense] = posUs;
    m_positionTickCount[dense] = 0;
    return true;
}

MprisVolumeUpdate MprisStore::setOptimisticVolume(MprisPlayerHandle handle, double volume) noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex || !std::isfinite(volume))
        return {};
    const double clamped = std::clamp(volume, 0.0, 1.0);
    const bool changed = !qFuzzyCompare(m_volume[dense] + 1.0, clamped + 1.0);
    if (changed)
        m_volume[dense] = clamped;
    return MprisVolumeUpdate{true, changed, clamped};
}

bool MprisStore::tryBeginRootRefresh(MprisPlayerHandle handle) noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return false;
    if ((m_flags[dense] & MprisFlagRefreshPendingRoot) != 0)
        return false;
    m_flags[dense] = static_cast<uint16_t>(m_flags[dense] | MprisFlagRefreshPendingRoot);
    return true;
}

void MprisStore::finishRootRefresh(MprisPlayerHandle handle) noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return;
    m_flags[dense] = static_cast<uint16_t>(m_flags[dense] & ~MprisFlagRefreshPendingRoot);
}

bool MprisStore::tryBeginPlayerRefresh(MprisPlayerHandle handle) noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return false;
    if ((m_flags[dense] & MprisFlagRefreshPendingPlayer) != 0)
        return false;
    m_flags[dense] = static_cast<uint16_t>(m_flags[dense] | MprisFlagRefreshPendingPlayer);
    return true;
}

void MprisStore::finishPlayerRefresh(MprisPlayerHandle handle) noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return;
    m_flags[dense] = static_cast<uint16_t>(m_flags[dense] & ~MprisFlagRefreshPendingPlayer);
}

void MprisStore::tickPositions(std::pmr::vector<MprisPlayerHandle>& outPositionChanged,
                               std::pmr::vector<MprisPlayerHandle>& outResyncNeeded)
{
    outPositionChanged.clear();
    outResyncNeeded.clear();
    if (m_playingCount == 0)
        return;

    outPositionChanged.reserve(m_playingCount);
    outResyncNeeded.reserve(m_playingCount);

    const std::size_t n = m_handles.size();
    for (std::size_t i = 0; i < n; ++i) {
        if (m_playbackState[i] != static_cast<uint8_t>(MprisPlaybackState::Playing))
            continue;

        ++m_positionTickCount[i];
        if (m_positionTickCount[i] >= kPositionResyncTicks) {
            m_positionTickCount[i] = 0;
            outResyncNeeded.push_back(m_handles[i]);
        } else {
            const int64_t prev = m_positionUs[i];
            const int64_t delta = static_cast<int64_t>(m_rate[i] * static_cast<double>(kPositionPollUs));
            int64_t next = 0;
            if (delta > 0) {
                if (prev > std::numeric_limits<int64_t>::max() - delta)
                    next = std::numeric_limits<int64_t>::max();
                else
                    next = std::max<int64_t>(0, prev + delta);
            } else if (delta < 0) {
                // delta is bounded by [-kMaxRate * kPositionPollUs, -1], so -delta cannot overflow.
                if (prev <= 0 || prev <= -delta)
                    next = 0;
                else
                    next = prev + delta;
            } else {
                next = std::max<int64_t>(0, prev);
            }
            m_positionUs[i] = next;
            if (next != prev)
                outPositionChanged.push_back(m_handles[i]);
        }
    }
}

void MprisStore::tickArtRetries(uint16_t elapsedMs, std::pmr::vector<MprisPlayerHandle>& outRefreshNeeded)
{
    outRefreshNeeded.clear();
    if (m_artRetryPendingCount == 0)
        return;

    outRefreshNeeded.reserve(m_artRetryPendingCount);

    const std::size_t n = m_handles.size();
    for (std::size_t i = 0; i < n; ++i) {
        const uint8_t stage = m_artRetryStage[i];
        if (stage >= kArtRetryDoneStage)
            continue;

        if ((m_flags[i] & MprisFlagArtUrlResolved) != 0 || !m_cold[i].trackArtUrl.isEmpty()) {
            completeArtRetryAtDense(static_cast<uint32_t>(i));
            continue;
        }

        const uint32_t nextElapsed = static_cast<uint32_t>(m_artRetryElapsedMs[i]) + elapsedMs;
        m_artRetryElapsedMs[i] =
            static_cast<uint16_t>(std::min<uint32_t>(nextElapsed, std::numeric_limits<uint16_t>::max()));

        bool crossedThreshold = false;
        while (m_artRetryStage[i] < kArtRetryDoneStage
               && m_artRetryElapsedMs[i] >= kArtRetryThresholdsMs[m_artRetryStage[i]]) {
            ++m_artRetryStage[i];
            crossedThreshold = true;
        }

        if (m_artRetryStage[i] >= kArtRetryDoneStage && m_artRetryPendingCount > 0)
            --m_artRetryPendingCount;

        if (crossedThreshold && m_playbackState[i] != static_cast<uint8_t>(MprisPlaybackState::Stopped)
            && (m_flags[i] & MprisFlagRefreshPendingPlayer) == 0) {
            m_flags[i] = static_cast<uint16_t>(m_flags[i] | MprisFlagRefreshPendingPlayer);
            outRefreshNeeded.push_back(m_handles[i]);
        }
    }
}

std::optional<MprisPlaybackState> MprisStore::playbackState(MprisPlayerHandle handle) const noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return std::nullopt;
    return playbackStateAtDense(dense);
}

std::optional<MprisLoopState> MprisStore::loopState(MprisPlayerHandle handle) const noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return std::nullopt;
    return loopStateAtDense(dense);
}

std::optional<int64_t> MprisStore::positionUs(MprisPlayerHandle handle) const noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return std::nullopt;
    return m_positionUs[dense];
}

std::optional<int64_t> MprisStore::lengthUs(MprisPlayerHandle handle) const noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return std::nullopt;
    return m_lengthUs[dense];
}

std::optional<double> MprisStore::volume(MprisPlayerHandle handle) const noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return std::nullopt;
    return m_volume[dense];
}

std::optional<double> MprisStore::rate(MprisPlayerHandle handle) const noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return std::nullopt;
    return m_rate[dense];
}

std::optional<uint16_t> MprisStore::capabilities(MprisPlayerHandle handle) const noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return std::nullopt;
    return m_flags[dense];
}

const MprisPlayerCold* MprisStore::cold(MprisPlayerHandle handle) const noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == MprisPlayerHandle::kInvalidIndex)
        return nullptr;
    return &m_cold[dense];
}

} // namespace PhosphorServiceMpris
