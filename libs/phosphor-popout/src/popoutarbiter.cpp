// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorPopout/PopoutArbiter.h>

#include <QHashFunctions>

#include <algorithm>
#include <utility>

namespace PhosphorPopout {

namespace {

[[nodiscard]] size_t hashNonEmpty(const QString& text) noexcept
{
    return text.isEmpty() ? size_t{0} : qHash(text);
}

} // namespace

void PopoutArbiter::reserve(uint32_t capacity)
{
    m_slots.reserve(capacity);
    m_freeSlots.reserve(capacity);
    m_handles.reserve(capacity);
    m_modes.reserve(capacity);
    m_transportHashes.reserve(capacity);
    m_popoutIdHashes.reserve(capacity);
    m_scopeHashes.reserve(capacity);
    m_cold.reserve(capacity);
}

uint32_t PopoutArbiter::count() const noexcept
{
    return static_cast<uint32_t>(m_handles.size());
}

bool PopoutArbiter::isEmpty() const noexcept
{
    return m_handles.empty();
}

uint32_t PopoutArbiter::modalCount() const noexcept
{
    return m_modalCount;
}

uint32_t PopoutArbiter::cooperativeCount() const noexcept
{
    return m_cooperativeCount;
}

bool PopoutArbiter::isModalActive() const noexcept
{
    return m_modalCount > 0;
}

uint32_t PopoutArbiter::resolveAlive(PopoutHandle handle) const noexcept
{
    if (handle.index >= m_slots.size() || handle.generation == 0)
        return PopoutHandle::kInvalidIndex;
    const Slot& slot = m_slots[handle.index];
    if (slot.state != SlotAlive || slot.generation != handle.generation)
        return PopoutHandle::kInvalidIndex;
    return slot.denseIndex;
}

bool PopoutArbiter::isAlive(PopoutHandle handle) const noexcept
{
    return resolveAlive(handle) != PopoutHandle::kInvalidIndex;
}

PopoutHandle PopoutArbiter::findByTransportHandle(const QString& transportHandle) const noexcept
{
    if (transportHandle.isEmpty() || m_handles.empty())
        return {};
    const size_t targetHash = qHash(transportHandle);
    const size_t n = m_transportHashes.size();
    for (size_t i = 0; i < n; ++i) {
        if (m_transportHashes[i] == targetHash && m_cold[i].transportHandle == transportHandle)
            return m_handles[i];
    }
    return {};
}

PopoutHandle PopoutArbiter::findByPopoutId(const QString& popoutId) const noexcept
{
    if (m_handles.empty())
        return {};
    const size_t targetHash = hashNonEmpty(popoutId);
    const size_t n = m_popoutIdHashes.size();
    for (size_t i = 0; i < n; ++i) {
        if (m_popoutIdHashes[i] == targetHash && m_cold[i].popoutId == popoutId)
            return m_handles[i];
    }
    return {};
}

PopoutHandle PopoutArbiter::findCooperativeInScope(const QString& scope) const noexcept
{
    if (m_cooperativeCount == 0)
        return {};
    const size_t targetHash = hashNonEmpty(scope);
    const uint8_t coopTag = static_cast<uint8_t>(ExclusiveMode::Cooperative);
    const size_t n = m_modes.size();
    for (size_t i = 0; i < n; ++i) {
        if (m_modes[i] == coopTag && m_scopeHashes[i] == targetHash && m_cold[i].scope == scope)
            return m_handles[i];
    }
    return {};
}

QString PopoutArbiter::transportHandleForId(const QString& popoutId) const
{
    const PopoutHandle handle = findByPopoutId(popoutId);
    const uint32_t dense = resolveAlive(handle);
    return dense != PopoutHandle::kInvalidIndex ? m_cold[dense].transportHandle : QString();
}

bool PopoutArbiter::isOpen(const QString& popoutId) const noexcept
{
    return findByPopoutId(popoutId).isValid();
}

OpenPlan PopoutArbiter::evaluateOpen(const QString& popoutId, const QString& scope, ExclusiveMode mode) const noexcept
{
    if (!popoutId.isEmpty() && findByPopoutId(popoutId).isValid())
        return OpenPlan{OpenDecision::RejectDuplicateId, {}, false};

    switch (mode) {
    case ExclusiveMode::Detached:
        return OpenPlan{OpenDecision::Allow, {}, false};
    case ExclusiveMode::Modal:
        return OpenPlan{OpenDecision::Allow, {}, m_cooperativeCount > 0};
    case ExclusiveMode::Cooperative:
        if (m_modalCount > 0)
            return OpenPlan{OpenDecision::RejectModalActive, {}, false};
        return OpenPlan{OpenDecision::Allow, findCooperativeInScope(scope), false};
    }
    return OpenPlan{OpenDecision::Allow, {}, false};
}

void PopoutArbiter::ensureInsertCapacity()
{
    const std::size_t denseSize = m_handles.size();
    if (denseSize == m_handles.capacity() || denseSize == m_modes.capacity()
        || denseSize == m_transportHashes.capacity() || denseSize == m_popoutIdHashes.capacity()
        || denseSize == m_scopeHashes.capacity() || denseSize == m_cold.capacity()) {
        const std::size_t nextCap = std::max<std::size_t>(16, std::max(denseSize + 1, m_handles.capacity() * 2));
        m_handles.reserve(nextCap);
        m_modes.reserve(nextCap);
        m_transportHashes.reserve(nextCap);
        m_popoutIdHashes.reserve(nextCap);
        m_scopeHashes.reserve(nextCap);
        m_cold.reserve(nextCap);
    }

    if (m_freeSlots.empty() && m_slots.size() == m_slots.capacity()) {
        const std::size_t nextSlots = std::max<std::size_t>(16, std::max(m_slots.size() + 1, m_slots.capacity() * 2));
        m_slots.reserve(nextSlots);
        m_freeSlots.reserve(nextSlots);
    } else if (m_freeSlots.capacity() < m_slots.size() + (m_freeSlots.empty() ? 1 : 0)) {
        m_freeSlots.reserve(std::max(m_slots.capacity(), m_slots.size() + 1));
    }
}

PopoutHandle PopoutArbiter::allocateSlot(uint32_t denseIndex) noexcept
{
    if (!m_freeSlots.empty()) {
        const uint32_t slotIndex = m_freeSlots.back();
        m_freeSlots.pop_back();
        Slot& slot = m_slots[slotIndex];
        slot.denseIndex = denseIndex;
        slot.state = SlotAlive;
        return PopoutHandle{slotIndex, slot.generation};
    }

    const uint32_t slotIndex = static_cast<uint32_t>(m_slots.size());
    m_slots.push_back(Slot{1, denseIndex, SlotAlive});
    return PopoutHandle{slotIndex, 1};
}

InsertResult PopoutArbiter::insert(const QString& transportHandle, const QString& popoutId, const QString& scope,
                                   ExclusiveMode mode)
{
    if (transportHandle.isEmpty())
        return {};

    const bool wasModalActive = m_modalCount > 0;
    const PopoutHandle existing = findByTransportHandle(transportHandle);
    if (existing.isValid()) {
        const uint32_t dense = m_slots[existing.index].denseIndex;
        const auto prevMode = static_cast<ExclusiveMode>(m_modes[dense]);
        if (prevMode == ExclusiveMode::Modal) {
            Q_ASSERT(m_modalCount > 0);
            if (m_modalCount > 0)
                --m_modalCount;
        } else if (prevMode == ExclusiveMode::Cooperative) {
            Q_ASSERT(m_cooperativeCount > 0);
            if (m_cooperativeCount > 0)
                --m_cooperativeCount;
        }

        m_modes[dense] = static_cast<uint8_t>(mode);
        m_popoutIdHashes[dense] = hashNonEmpty(popoutId);
        m_scopeHashes[dense] = hashNonEmpty(scope);
        m_cold[dense].popoutId = popoutId;
        m_cold[dense].scope = scope;

        if (mode == ExclusiveMode::Modal)
            ++m_modalCount;
        else if (mode == ExclusiveMode::Cooperative)
            ++m_cooperativeCount;

        return InsertResult{existing, !wasModalActive && m_modalCount > 0, wasModalActive && m_modalCount == 0};
    }

    // Reserve all parallel arrays and slot tables before mutating any state so
    // an allocation failure leaves every table intact and remove() stays noexcept.
    ensureInsertCapacity();

    const uint32_t dense = static_cast<uint32_t>(m_handles.size());
    const PopoutHandle handle = allocateSlot(dense);

    m_handles.push_back(handle);
    m_modes.push_back(static_cast<uint8_t>(mode));
    m_transportHashes.push_back(qHash(transportHandle));
    m_popoutIdHashes.push_back(hashNonEmpty(popoutId));
    m_scopeHashes.push_back(hashNonEmpty(scope));
    m_cold.push_back(PopoutCold{transportHandle, popoutId, scope});

    if (mode == ExclusiveMode::Modal)
        ++m_modalCount;
    else if (mode == ExclusiveMode::Cooperative)
        ++m_cooperativeCount;

    return InsertResult{handle, !wasModalActive && m_modalCount > 0, false};
}

RemoveResult PopoutArbiter::removeAtDense(uint32_t denseIndex) noexcept
{
    const PopoutHandle handle = m_handles[denseIndex];
    const auto removedMode = static_cast<ExclusiveMode>(m_modes[denseIndex]);

    RemoveResult result;
    result.removed = true;
    result.popoutId = std::move(m_cold[denseIndex].popoutId);
    result.transportHandle = std::move(m_cold[denseIndex].transportHandle);

    if (removedMode == ExclusiveMode::Modal) {
        Q_ASSERT(m_modalCount > 0);
        if (m_modalCount > 0) {
            --m_modalCount;
            result.modalDeactivated = (m_modalCount == 0);
        }
    } else if (removedMode == ExclusiveMode::Cooperative) {
        Q_ASSERT(m_cooperativeCount > 0);
        if (m_cooperativeCount > 0)
            --m_cooperativeCount;
    }

    const uint32_t last = static_cast<uint32_t>(m_handles.size() - 1);
    if (denseIndex != last) {
        const PopoutHandle movedHandle = m_handles[last];
        m_handles[denseIndex] = movedHandle;
        m_modes[denseIndex] = m_modes[last];
        m_transportHashes[denseIndex] = m_transportHashes[last];
        m_popoutIdHashes[denseIndex] = m_popoutIdHashes[last];
        m_scopeHashes[denseIndex] = m_scopeHashes[last];
        m_cold[denseIndex] = std::move(m_cold[last]);
        m_slots[movedHandle.index].denseIndex = denseIndex;
    }

    m_handles.pop_back();
    m_modes.pop_back();
    m_transportHashes.pop_back();
    m_popoutIdHashes.pop_back();
    m_scopeHashes.pop_back();
    m_cold.pop_back();

    Slot& slot = m_slots[handle.index];
    ++slot.generation;
    if (slot.generation == 0)
        slot.generation = 1;
    slot.denseIndex = PopoutHandle::kInvalidIndex;
    slot.state = SlotFree;
    m_freeSlots.push_back(handle.index);

    return result;
}

RemoveResult PopoutArbiter::remove(PopoutHandle handle) noexcept
{
    const uint32_t dense = resolveAlive(handle);
    if (dense == PopoutHandle::kInvalidIndex)
        return {};
    return removeAtDense(dense);
}

RemoveResult PopoutArbiter::removeByTransportHandle(const QString& transportHandle) noexcept
{
    const PopoutHandle handle = findByTransportHandle(transportHandle);
    const uint32_t dense = resolveAlive(handle);
    if (dense == PopoutHandle::kInvalidIndex)
        return {};
    return removeAtDense(dense);
}

template<typename Vector>
void PopoutArbiter::collectCooperativesImpl(Vector& out) const
{
    out.clear();
    if (m_cooperativeCount == 0)
        return;
    out.reserve(m_cooperativeCount);
    const uint8_t coopTag = static_cast<uint8_t>(ExclusiveMode::Cooperative);
    const size_t n = m_modes.size();
    for (size_t i = 0; i < n; ++i) {
        if (m_modes[i] == coopTag)
            out.push_back(m_handles[i]);
    }
}

template<typename Vector>
void PopoutArbiter::collectAllImpl(Vector& out) const
{
    out.assign(m_handles.cbegin(), m_handles.cend());
}

void PopoutArbiter::collectCooperatives(std::pmr::vector<PopoutHandle>& out) const
{
    collectCooperativesImpl(out);
}

void PopoutArbiter::collectCooperatives(std::vector<PopoutHandle>& out) const
{
    collectCooperativesImpl(out);
}

void PopoutArbiter::collectAll(std::pmr::vector<PopoutHandle>& out) const
{
    collectAllImpl(out);
}

void PopoutArbiter::collectAll(std::vector<PopoutHandle>& out) const
{
    collectAllImpl(out);
}

std::optional<ExclusiveMode> PopoutArbiter::mode(PopoutHandle handle) const noexcept
{
    const uint32_t dense = resolveAlive(handle);
    if (dense == PopoutHandle::kInvalidIndex)
        return std::nullopt;
    return static_cast<ExclusiveMode>(m_modes[dense]);
}

const PopoutCold* PopoutArbiter::cold(PopoutHandle handle) const noexcept
{
    const uint32_t dense = resolveAlive(handle);
    return dense != PopoutHandle::kInvalidIndex ? &m_cold[dense] : nullptr;
}

} // namespace PhosphorPopout
