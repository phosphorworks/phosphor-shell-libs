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

void Removals::begin(const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    m_running.push_back(entry);
}

void Removals::end(const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    // Two objects can empty at once, so the same entry can be there twice.
    if (const auto found = std::ranges::find(m_running, entry); found != m_running.end()) {
        m_running.erase(found);
    }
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

} // namespace PhosphorServiceFiles
