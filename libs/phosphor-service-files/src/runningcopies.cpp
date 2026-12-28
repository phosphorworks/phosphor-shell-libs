// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "runningcopies.h"

#include <QMutexLocker>

#include <algorithm>

namespace PhosphorServiceFiles {

RunningCopies& RunningCopies::shared()
{
    static auto* const copies = new RunningCopies;
    return *copies;
}

void RunningCopies::begin(const NodeId& folder, const QByteArray& name)
{
    const QMutexLocker lock(&m_mutex);
    m_copies.push_back({folder, name, {}});
}

void RunningCopies::setEntry(const QByteArray& name, const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    if (const auto found = std::ranges::find(m_copies, name, &Copy::name); found != m_copies.end()) {
        found->entry = entry;
    }
}

void RunningCopies::end(const QByteArray& name)
{
    const QMutexLocker lock(&m_mutex);
    std::erase_if(m_copies, [&name](const Copy& copy) {
        return copy.name == name;
    });
}

bool RunningCopies::has(const NodeId& folder, const QByteArray& name, const NodeId& entry)
{
    const QMutexLocker lock(&m_mutex);
    return std::ranges::any_of(m_copies, [&](const Copy& copy) {
        return copy.entry == entry || (copy.name == name && copy.folder == folder);
    });
}

} // namespace PhosphorServiceFiles
