// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "removals.h"

#include <QMutexLocker>

#include <algorithm>

namespace PhosphorServiceFiles {

Removals& Removals::shared()
{
    static auto* const removals = new Removals;
    return *removals;
}

namespace {

/// The time between two looks at the stop while an undo has the entry.
constexpr unsigned long kStopCheckMs = 50;

/// Two objects can empty at once, so the same entry can be there twice.
void eraseOne(std::vector<NodeId>& entries, const NodeId& entry)
{
    if (const auto found = std::ranges::find(entries, entry); found != entries.end()) {
        entries.erase(found);
    }
}

} // namespace

bool Removals::claim(std::vector<NodeId>& entries, const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    if (std::ranges::contains(m_marked, entry)) {
        return false;
    }
    entries.push_back(entry);
    return true;
}

bool Removals::begin(const NodeId& entry)
{
    return claim(m_running, entry);
}

void Removals::end(const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    eraseOne(m_running, entry);
}

bool Removals::hide(const NodeId& entry)
{
    return claim(m_hidden, entry);
}

void Removals::show(const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    eraseOne(m_hidden, entry);
}

bool Removals::isHidden(const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    return std::ranges::contains(m_hidden, entry) || std::ranges::contains(m_keptHidden, entry);
}

void Removals::keepHidden(const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    if (!std::ranges::contains(m_keptHidden, entry)) {
        m_keptHidden.push_back(entry);
    }
}

bool Removals::isKeptHidden(const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    return std::ranges::contains(m_keptHidden, entry);
}

void Removals::forgetHidden(const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    std::erase(m_keptHidden, entry);
}

bool Removals::isRunning(const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    return std::ranges::contains(m_running, entry);
}

std::optional<std::expected<void, int>> Removals::moveBack(const NodeId& entry,
                                                           const std::function<std::expected<void, int>()>& move)
{
    const QMutexLocker lock(&m_mutex);
    if (std::ranges::contains(m_running, entry)) {
        return std::nullopt;
    }
    return move();
}

bool Removals::mark(const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    if (std::ranges::contains(m_running, entry) || std::ranges::contains(m_hidden, entry)) {
        return false;
    }
    m_marked.push_back(entry);
    return true;
}

void Removals::unmark(const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    eraseOne(m_marked, entry);
    m_unmarked.wakeAll();
}

bool Removals::waitForUndo(const NodeId& entry, const std::function<bool()>& shouldStop)
{
    const QMutexLocker lock(&m_mutex);
    while (std::ranges::contains(m_marked, entry)) {
        if (shouldStop()) {
            return false;
        }
        // Nothing wakes this thread for a stop.
        m_unmarked.wait(&m_mutex, kStopCheckMs);
    }
    return true;
}

void Removals::setPartial(const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    if (!std::ranges::contains(m_partial, entry)) {
        m_partial.push_back(entry);
    }
}

bool Removals::isPartial(const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    return std::ranges::contains(m_partial, entry);
}

bool Removals::takePartial(const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    return std::erase(m_partial, entry) > 0;
}

UndoMark::UndoMark(const NodeId& entry)
    : m_entry(entry)
    , m_isSet(Removals::shared().mark(entry))
{
}

UndoMark::~UndoMark()
{
    if (m_isSet) {
        Removals::shared().unmark(m_entry);
    }
}

} // namespace PhosphorServiceFiles
