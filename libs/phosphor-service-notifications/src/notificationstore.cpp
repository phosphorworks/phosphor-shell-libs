// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNotifications/NotificationStore.h>

#include <algorithm>
#include <utility>

namespace PhosphorServiceNotifications {

namespace {

[[nodiscard]] bool actionsContainInlineReply(const QStringList& actions) noexcept
{
    for (qsizetype i = 0; i + 1 < actions.size(); i += 2) {
        if (actions[i] == QLatin1String("inline-reply"))
            return true;
    }
    return false;
}

[[nodiscard]] uint8_t buildFlags(const NotificationInput& input, uint8_t preservedPaused) noexcept
{
    uint8_t flags = preservedPaused;
    if (input.resident)
        flags |= FlagResident;
    if (input.transient)
        flags |= FlagTransient;
    if (input.suppressSound)
        flags |= FlagSuppressSound;
    if (!input.image.isNull())
        flags |= FlagHasImage;
    if (actionsContainInlineReply(input.actions))
        flags |= FlagHasInlineReply;
    return flags;
}

void writeCold(NotificationCold& dst, const NotificationInput& src)
{
    dst.appName = src.appName;
    dst.appIcon = src.appIcon;
    dst.summary = src.summary;
    dst.body = src.body;
    dst.actions = src.actions;
    dst.category = src.category;
    dst.desktopEntry = src.desktopEntry;
    dst.image = src.image;
    dst.hints = src.hints;
    dst.sender = src.sender;
}

[[nodiscard]] int64_t saturatingDeadline(int64_t nowMonotonicMs, int32_t deltaMs) noexcept
{
    constexpr int64_t kMaxActiveDeadline = NotificationStore::kNoDeadline - 1;
    const int64_t delta = static_cast<int64_t>(deltaMs);
    if (nowMonotonicMs >= kMaxActiveDeadline - delta)
        return kMaxActiveDeadline;
    return nowMonotonicMs + delta;
}

} // namespace

void NotificationStore::reserve(uint32_t capacity)
{
    m_slots.reserve(capacity);
    m_freeSlots.reserve(capacity);
    m_handles.reserve(capacity);
    m_ids.reserve(capacity);
    m_urgencies.reserve(capacity);
    m_flags.reserve(capacity);
    m_values.reserve(capacity);
    m_expireTimeouts.reserve(capacity);
    m_deadlinesMs.reserve(capacity);
    m_remainingMs.reserve(capacity);
    m_timestampsMs.reserve(capacity);
    m_cold.reserve(capacity);
    m_order.reserve(capacity);
}

uint32_t NotificationStore::liveCount() const noexcept
{
    return static_cast<uint32_t>(m_order.size());
}

bool NotificationStore::isEmpty() const noexcept
{
    return m_order.empty();
}

uint32_t NotificationStore::slotCapacity() const noexcept
{
    return static_cast<uint32_t>(m_slots.size());
}

int32_t NotificationStore::defaultExpireTimeout() const noexcept
{
    return m_defaultExpireMs;
}

void NotificationStore::setDefaultExpireTimeout(int32_t ms) noexcept
{
    m_defaultExpireMs = ms;
}

uint32_t NotificationStore::resolveAlive(NotificationHandle handle) const noexcept
{
    if (handle.index >= m_slots.size() || handle.generation == 0)
        return NotificationHandle::kInvalidIndex;
    const Slot& slot = m_slots[handle.index];
    if (slot.state != SlotAlive || slot.generation != handle.generation)
        return NotificationHandle::kInvalidIndex;
    return slot.denseIndex;
}

uint32_t NotificationStore::resolveReadable(NotificationHandle handle) const noexcept
{
    if (handle.index >= m_slots.size() || handle.generation == 0)
        return NotificationHandle::kInvalidIndex;
    const Slot& slot = m_slots[handle.index];
    if (slot.state == SlotFree || slot.generation != handle.generation)
        return NotificationHandle::kInvalidIndex;
    return slot.denseIndex;
}

bool NotificationStore::isAlive(NotificationHandle handle) const noexcept
{
    return resolveAlive(handle) != NotificationHandle::kInvalidIndex;
}

bool NotificationStore::isReadable(NotificationHandle handle) const noexcept
{
    return resolveReadable(handle) != NotificationHandle::kInvalidIndex;
}

uint32_t NotificationStore::findOrderIndex(uint32_t id) const noexcept
{
    if (id == 0 || m_order.empty())
        return NotificationHandle::kInvalidIndex;
    const auto it =
        std::lower_bound(m_order.cbegin(), m_order.cend(), id, [](const NotificationOrderEntry& entry, uint32_t key) {
            return entry.id < key;
        });
    if (it == m_order.cend() || it->id != id)
        return NotificationHandle::kInvalidIndex;
    return static_cast<uint32_t>(it - m_order.cbegin());
}

NotificationHandle NotificationStore::findById(uint32_t id) const noexcept
{
    const uint32_t orderIdx = findOrderIndex(id);
    if (orderIdx == NotificationHandle::kInvalidIndex)
        return {};
    return m_order[orderIdx].handle;
}

const std::vector<NotificationOrderEntry>& NotificationStore::ordered() const noexcept
{
    return m_order;
}

bool NotificationStore::containsId(uint32_t id) const noexcept
{
    if (findOrderIndex(id) != NotificationHandle::kInvalidIndex)
        return true;
    if (m_closingCount > 0) {
        return std::find(m_ids.cbegin(), m_ids.cend(), id) != m_ids.cend();
    }
    return false;
}

uint32_t NotificationStore::allocateId() noexcept
{
    ++m_nextId;
    if (m_nextId != 0 && m_closingCount == 0 && (m_order.empty() || m_nextId > m_order.back().id))
        return m_nextId;

    while (m_nextId == 0 || containsId(m_nextId))
        ++m_nextId;
    return m_nextId;
}

NotificationHandle NotificationStore::allocateSlot(uint32_t denseIndex)
{
    if (!m_freeSlots.empty()) {
        const uint32_t slotIndex = m_freeSlots.back();
        m_freeSlots.pop_back();
        Slot& slot = m_slots[slotIndex];
        slot.denseIndex = denseIndex;
        slot.state = SlotAlive;
        return NotificationHandle{slotIndex, slot.generation};
    }

    const uint32_t slotIndex = static_cast<uint32_t>(m_slots.size());
    m_slots.push_back(Slot{1, denseIndex, SlotAlive});
    // Pre-reserve the free list whenever m_slots grows so finalizeClose() stays noexcept and allocation-free.
    if (m_freeSlots.capacity() < m_slots.capacity())
        m_freeSlots.reserve(m_slots.capacity());
    return NotificationHandle{slotIndex, 1};
}

void NotificationStore::setDeadlineDense(uint32_t denseIndex, int64_t newDeadline) noexcept
{
    const int64_t oldDeadline = m_deadlinesMs[denseIndex];
    if (oldDeadline == newDeadline)
        return;

    if (oldDeadline == kNoDeadline)
        ++m_activeExpiryCount;
    else if (newDeadline == kNoDeadline)
        --m_activeExpiryCount;

    m_deadlinesMs[denseIndex] = newDeadline;
    if (m_activeExpiryCount == 0) {
        m_earliestDeadlineMs = kNoDeadline;
        m_earliestDirty = false;
    } else if (newDeadline < m_earliestDeadlineMs) {
        m_earliestDeadlineMs = newDeadline;
    } else if (oldDeadline == m_earliestDeadlineMs && newDeadline > oldDeadline) {
        m_earliestDirty = true;
    }
}

void NotificationStore::armExpiryDense(uint32_t denseIndex, int64_t nowMonotonicMs) noexcept
{
    int32_t effective = m_expireTimeouts[denseIndex];
    if (effective < 0) {
        const auto urgency = static_cast<NotificationUrgency>(m_urgencies[denseIndex]);
        effective = (urgency == NotificationUrgency::Critical) ? 0 : m_defaultExpireMs;
    }

    if (effective <= 0) {
        m_flags[denseIndex] &= static_cast<uint8_t>(~FlagHasExpiry);
        m_remainingMs[denseIndex] = 0;
        setDeadlineDense(denseIndex, kNoDeadline);
        return;
    }

    m_flags[denseIndex] |= FlagHasExpiry;
    if ((m_flags[denseIndex] & FlagPaused) != 0) {
        m_remainingMs[denseIndex] = effective;
        setDeadlineDense(denseIndex, kNoDeadline);
        return;
    }

    const int64_t newDeadline = saturatingDeadline(nowMonotonicMs, effective);
    m_remainingMs[denseIndex] = 0;
    setDeadlineDense(denseIndex, newDeadline);
}

IngestResult NotificationStore::ingest(const NotificationInput& input, int64_t nowMonotonicMs, int64_t nowEpochMs)
{
    uint32_t replacesId = input.replacesId;
    uint32_t orderIdx = NotificationHandle::kInvalidIndex;
    NotificationHandle handle{};
    uint32_t dense = NotificationHandle::kInvalidIndex;

    if (replacesId != 0) {
        orderIdx = findOrderIndex(replacesId);
        if (orderIdx != NotificationHandle::kInvalidIndex) {
            handle = m_order[orderIdx].handle;
            dense = resolveAlive(handle);
            // A non-empty D-Bus sender may only replace notifications it owns.
            if (dense != NotificationHandle::kInvalidIndex && !input.sender.isEmpty()
                && m_cold[dense].sender != input.sender) {
                replacesId = 0;
                orderIdx = NotificationHandle::kInvalidIndex;
                handle = {};
                dense = NotificationHandle::kInvalidIndex;
            }
        }
    }

    if (dense != NotificationHandle::kInvalidIndex) {
        const uint8_t preservedPaused = static_cast<uint8_t>(m_flags[dense] & FlagPaused);
        m_urgencies[dense] = static_cast<uint8_t>(input.urgency);
        m_flags[dense] = buildFlags(input, preservedPaused);
        m_values[dense] = input.value;
        m_expireTimeouts[dense] = input.expireTimeout;
        writeCold(m_cold[dense], input);
        armExpiryDense(dense, nowMonotonicMs);
        return IngestResult{handle, replacesId, orderIdx, true};
    }

    const uint32_t newId = allocateId();
    const uint32_t newDense = static_cast<uint32_t>(m_handles.size());
    const NotificationHandle newHandle = allocateSlot(newDense);

    m_handles.push_back(newHandle);
    m_ids.push_back(newId);
    m_urgencies.push_back(static_cast<uint8_t>(input.urgency));
    m_flags.push_back(buildFlags(input, FlagNone));
    m_values.push_back(input.value);
    m_expireTimeouts.push_back(input.expireTimeout);
    m_deadlinesMs.push_back(kNoDeadline);
    m_remainingMs.push_back(0);
    m_timestampsMs.push_back(nowEpochMs);
    m_cold.emplace_back();
    writeCold(m_cold.back(), input);

    uint32_t insertOrderIdx = 0;
    if (m_order.empty() || newId > m_order.back().id) {
        insertOrderIdx = static_cast<uint32_t>(m_order.size());
        m_order.push_back(NotificationOrderEntry{newId, newHandle});
    } else {
        const auto it = std::lower_bound(m_order.cbegin(), m_order.cend(), newId,
                                         [](const NotificationOrderEntry& entry, uint32_t key) {
                                             return entry.id < key;
                                         });
        insertOrderIdx = static_cast<uint32_t>(it - m_order.cbegin());
        m_order.insert(it, NotificationOrderEntry{newId, newHandle});
    }

    armExpiryDense(newDense, nowMonotonicMs);
    return IngestResult{newHandle, newId, insertOrderIdx, false};
}

bool NotificationStore::setExpiryPaused(NotificationHandle handle, bool paused, int64_t nowMonotonicMs) noexcept
{
    const uint32_t dense = resolveAlive(handle);
    if (dense == NotificationHandle::kInvalidIndex)
        return false;

    const bool currentlyPaused = (m_flags[dense] & FlagPaused) != 0;
    if (currentlyPaused == paused)
        return false;

    if (paused) {
        m_flags[dense] |= FlagPaused;
        if ((m_flags[dense] & FlagHasExpiry) != 0 && m_deadlinesMs[dense] != kNoDeadline) {
            const int64_t rem = m_deadlinesMs[dense] - nowMonotonicMs;
            m_remainingMs[dense] =
                static_cast<int32_t>(std::clamp<int64_t>(rem, 1, std::numeric_limits<int32_t>::max()));
            setDeadlineDense(dense, kNoDeadline);
        }
    } else {
        m_flags[dense] &= static_cast<uint8_t>(~FlagPaused);
        if ((m_flags[dense] & FlagHasExpiry) != 0 && m_remainingMs[dense] > 0) {
            const int64_t newDeadline = saturatingDeadline(nowMonotonicMs, m_remainingMs[dense]);
            m_remainingMs[dense] = 0;
            setDeadlineDense(dense, newDeadline);
        }
    }
    return true;
}

bool NotificationStore::beginClose(NotificationHandle handle, uint32_t* outId, uint32_t* outOrderIndex) noexcept
{
    const uint32_t dense = resolveAlive(handle);
    if (dense == NotificationHandle::kInvalidIndex)
        return false;

    const uint32_t notifId = m_ids[dense];
    const uint32_t orderIdx = findOrderIndex(notifId);
    if (orderIdx != NotificationHandle::kInvalidIndex)
        m_order.erase(m_order.begin() + orderIdx);

    if (outId)
        *outId = notifId;
    if (outOrderIndex)
        *outOrderIndex = orderIdx;

    setDeadlineDense(dense, kNoDeadline);

    m_slots[handle.index].state = SlotClosing;
    ++m_closingCount;
    return true;
}

void NotificationStore::finalizeClose(NotificationHandle handle) noexcept
{
    if (handle.index >= m_slots.size() || handle.generation == 0)
        return;

    Slot& slot = m_slots[handle.index];
    if (slot.generation != handle.generation || slot.state == SlotFree)
        return;

    if (slot.state == SlotAlive) {
        if (!beginClose(handle))
            return;
    }

    --m_closingCount;

    const uint32_t dense = slot.denseIndex;
    const uint32_t last = static_cast<uint32_t>(m_handles.size() - 1);
    if (dense != last) {
        const NotificationHandle movedHandle = m_handles[last];
        m_handles[dense] = movedHandle;
        m_ids[dense] = m_ids[last];
        m_urgencies[dense] = m_urgencies[last];
        m_flags[dense] = m_flags[last];
        m_values[dense] = m_values[last];
        m_expireTimeouts[dense] = m_expireTimeouts[last];
        m_deadlinesMs[dense] = m_deadlinesMs[last];
        m_remainingMs[dense] = m_remainingMs[last];
        m_timestampsMs[dense] = m_timestampsMs[last];
        m_cold[dense] = std::move(m_cold[last]);
        m_slots[movedHandle.index].denseIndex = dense;
    }

    m_handles.pop_back();
    m_ids.pop_back();
    m_urgencies.pop_back();
    m_flags.pop_back();
    m_values.pop_back();
    m_expireTimeouts.pop_back();
    m_deadlinesMs.pop_back();
    m_remainingMs.pop_back();
    m_timestampsMs.pop_back();
    m_cold.pop_back();

    ++slot.generation;
    if (slot.generation == 0)
        slot.generation = 1;
    slot.denseIndex = NotificationHandle::kInvalidIndex;
    slot.state = SlotFree;
    m_freeSlots.push_back(handle.index);
}

bool NotificationStore::close(NotificationHandle handle) noexcept
{
    if (!beginClose(handle))
        return false;
    finalizeClose(handle);
    return true;
}

int64_t NotificationStore::nextDeadlineMs() const noexcept
{
    if (m_activeExpiryCount == 0) {
        m_earliestDeadlineMs = kNoDeadline;
        m_earliestDirty = false;
        return kNoDeadline;
    }
    if (m_earliestDirty) {
        int64_t earliest = kNoDeadline;
        for (const int64_t deadline : m_deadlinesMs) {
            if (deadline < earliest)
                earliest = deadline;
        }
        m_earliestDeadlineMs = earliest;
        m_earliestDirty = false;
    }
    return m_earliestDeadlineMs;
}

template<typename Vector>
void NotificationStore::collectExpiredImpl(int64_t nowMonotonicMs, Vector& out) const
{
    out.clear();
    if (m_activeExpiryCount == 0 || nextDeadlineMs() > nowMonotonicMs)
        return;

    const size_t count = m_deadlinesMs.size();
    for (size_t i = 0; i < count; ++i) {
        if (m_deadlinesMs[i] != kNoDeadline && m_deadlinesMs[i] <= nowMonotonicMs)
            out.push_back(m_handles[i]);
    }

    if (out.size() > 1) {
        std::sort(out.begin(), out.end(), [this](NotificationHandle a, NotificationHandle b) {
            return id(a) < id(b);
        });
    }
}

void NotificationStore::collectExpired(int64_t nowMonotonicMs, std::pmr::vector<NotificationHandle>& out) const
{
    collectExpiredImpl(nowMonotonicMs, out);
}

void NotificationStore::collectExpired(int64_t nowMonotonicMs, std::vector<NotificationHandle>& out) const
{
    collectExpiredImpl(nowMonotonicMs, out);
}

ActionCheckResult NotificationStore::checkAction(NotificationHandle handle, const QString& actionKey) const
{
    const uint32_t dense = resolveAlive(handle);
    if (dense == NotificationHandle::kInvalidIndex || actionKey == QLatin1String("inline-reply"))
        return {};

    const QStringList& actions = m_cold[dense].actions;
    bool advertised = false;
    for (qsizetype i = 0; i + 1 < actions.size(); i += 2) {
        if (actions[i] == actionKey) {
            advertised = true;
            break;
        }
    }
    if (!advertised)
        return {};

    const bool resident = (m_flags[dense] & FlagResident) != 0;
    return ActionCheckResult{true, !resident};
}

ActionCheckResult NotificationStore::checkReply(NotificationHandle handle, const QString& text) const
{
    const uint32_t dense = resolveAlive(handle);
    if (dense == NotificationHandle::kInvalidIndex)
        return {};
    if ((m_flags[dense] & FlagHasInlineReply) == 0)
        return {};

    const bool hasNonSpace = std::any_of(text.cbegin(), text.cend(), [](QChar c) {
        return !c.isSpace();
    });
    if (!hasNonSpace)
        return {};

    const bool resident = (m_flags[dense] & FlagResident) != 0;
    return ActionCheckResult{true, !resident};
}

uint32_t NotificationStore::id(NotificationHandle handle) const noexcept
{
    const uint32_t dense = resolveReadable(handle);
    return dense != NotificationHandle::kInvalidIndex ? m_ids[dense] : 0;
}

NotificationUrgency NotificationStore::urgency(NotificationHandle handle) const noexcept
{
    const uint32_t dense = resolveReadable(handle);
    return dense != NotificationHandle::kInvalidIndex ? static_cast<NotificationUrgency>(m_urgencies[dense])
                                                      : NotificationUrgency::Normal;
}

uint8_t NotificationStore::flags(NotificationHandle handle) const noexcept
{
    const uint32_t dense = resolveReadable(handle);
    return dense != NotificationHandle::kInvalidIndex ? m_flags[dense] : static_cast<uint8_t>(FlagNone);
}

bool NotificationStore::isResident(NotificationHandle handle) const noexcept
{
    return (flags(handle) & FlagResident) != 0;
}

bool NotificationStore::isTransient(NotificationHandle handle) const noexcept
{
    return (flags(handle) & FlagTransient) != 0;
}

bool NotificationStore::isSuppressSound(NotificationHandle handle) const noexcept
{
    return (flags(handle) & FlagSuppressSound) != 0;
}

bool NotificationStore::isPaused(NotificationHandle handle) const noexcept
{
    return (flags(handle) & FlagPaused) != 0;
}

bool NotificationStore::hasExpiry(NotificationHandle handle) const noexcept
{
    return (flags(handle) & FlagHasExpiry) != 0;
}

bool NotificationStore::hasImage(NotificationHandle handle) const noexcept
{
    return (flags(handle) & FlagHasImage) != 0;
}

bool NotificationStore::hasInlineReply(NotificationHandle handle) const noexcept
{
    return (flags(handle) & FlagHasInlineReply) != 0;
}

int32_t NotificationStore::value(NotificationHandle handle) const noexcept
{
    const uint32_t dense = resolveReadable(handle);
    return dense != NotificationHandle::kInvalidIndex ? m_values[dense] : -1;
}

int32_t NotificationStore::expireTimeout(NotificationHandle handle) const noexcept
{
    const uint32_t dense = resolveReadable(handle);
    return dense != NotificationHandle::kInvalidIndex ? m_expireTimeouts[dense] : -1;
}

int64_t NotificationStore::deadlineMs(NotificationHandle handle) const noexcept
{
    const uint32_t dense = resolveReadable(handle);
    return dense != NotificationHandle::kInvalidIndex ? m_deadlinesMs[dense] : kNoDeadline;
}

int32_t NotificationStore::remainingMs(NotificationHandle handle) const noexcept
{
    const uint32_t dense = resolveReadable(handle);
    return dense != NotificationHandle::kInvalidIndex ? m_remainingMs[dense] : 0;
}

int64_t NotificationStore::timestampMs(NotificationHandle handle) const noexcept
{
    const uint32_t dense = resolveReadable(handle);
    return dense != NotificationHandle::kInvalidIndex ? m_timestampsMs[dense] : 0;
}

const NotificationCold* NotificationStore::cold(NotificationHandle handle) const noexcept
{
    const uint32_t dense = resolveReadable(handle);
    return dense != NotificationHandle::kInvalidIndex ? &m_cold[dense] : nullptr;
}

} // namespace PhosphorServiceNotifications
