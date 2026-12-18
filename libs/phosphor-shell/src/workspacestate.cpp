// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "workspacestate_p.h"

#include <QVarLengthArray>

#include <algorithm>
#include <utility>

namespace PhosphorShell {

int WorkspaceState::slotFor(Key workspace) const noexcept
{
    const auto it = m_keyToSlot.constFind(workspace);
    return it == m_keyToSlot.constEnd() ? -1 : it.value();
}

int WorkspaceState::groupIndex(Key group) const noexcept
{
    if (group == 0) {
        return -1;
    }
    const int n = static_cast<int>(m_groups.size());
    for (int i = 0; i < n; ++i) {
        if (m_groups[static_cast<std::size_t>(i)] == group) {
            return i;
        }
    }
    return -1;
}

int WorkspaceState::groupRank(Key group) const noexcept
{
    const int idx = groupIndex(group);
    return idx >= 0 ? idx : static_cast<int>(m_groups.size());
}

WorkspaceState::Key WorkspaceState::addWorkspace()
{
    const Key key = m_nextKey++;
    const int slot = static_cast<int>(m_keys.size());
    m_keys.push_back(key);
    m_states.push_back(0u);
    m_workspaceCapabilities.push_back(0u);
    m_workspaceGroups.push_back(0u);
    m_protocolIds.emplace_back();
    m_names.emplace_back();
    m_coordinates.emplace_back();
    m_keyToSlot.insert(key, slot);
    m_dirty = true;
    return key;
}

WorkspaceState::Key WorkspaceState::addGroup()
{
    const Key key = m_nextKey++;
    m_groups.push_back(key);
    m_groupCapabilities.push_back(0u);
    m_dirty = true;
    return key;
}

void WorkspaceState::setId(Key workspace, const QString& id)
{
    const int slot = slotFor(workspace);
    if (slot >= 0) {
        m_protocolIds[static_cast<std::size_t>(slot)] = id;
        m_dirty = true;
    }
}

void WorkspaceState::setName(Key workspace, const QString& name)
{
    const int slot = slotFor(workspace);
    if (slot >= 0) {
        m_names[static_cast<std::size_t>(slot)] = name;
        m_dirty = true;
    }
}

void WorkspaceState::setCoordinates(Key workspace, const QList<uint32_t>& coordinates)
{
    const int slot = slotFor(workspace);
    if (slot >= 0) {
        m_coordinates[static_cast<std::size_t>(slot)] = coordinates;
        m_dirty = true;
    }
}

void WorkspaceState::setState(Key workspace, uint32_t state)
{
    const int slot = slotFor(workspace);
    if (slot >= 0) {
        m_states[static_cast<std::size_t>(slot)] = state;
        m_dirty = true;
    }
}

void WorkspaceState::setGroupCapabilities(Key group, uint32_t capabilities)
{
    const int idx = groupIndex(group);
    if (idx >= 0) {
        m_groupCapabilities[static_cast<std::size_t>(idx)] = capabilities;
        m_dirty = true;
    }
}

void WorkspaceState::setWorkspaceCapabilities(Key workspace, uint32_t capabilities)
{
    const int slot = slotFor(workspace);
    if (slot >= 0) {
        m_workspaceCapabilities[static_cast<std::size_t>(slot)] = capabilities;
        m_dirty = true;
    }
}

void WorkspaceState::enterGroup(Key group, Key workspace)
{
    const int slot = slotFor(workspace);
    if (slot >= 0 && std::find(m_groups.cbegin(), m_groups.cend(), group) != m_groups.cend()) {
        m_workspaceGroups[static_cast<std::size_t>(slot)] = group;
        m_dirty = true;
    }
}

void WorkspaceState::leaveGroup(Key group, Key workspace)
{
    const int slot = slotFor(workspace);
    if (slot >= 0 && m_workspaceGroups[static_cast<std::size_t>(slot)] == group) {
        m_workspaceGroups[static_cast<std::size_t>(slot)] = 0;
        m_dirty = true;
    }
}

void WorkspaceState::removeWorkspace(Key workspace)
{
    const auto it = m_keyToSlot.find(workspace);
    if (it == m_keyToSlot.end()) {
        return;
    }
    const std::size_t slot = static_cast<std::size_t>(it.value());
    const std::size_t last = m_keys.size() - 1;
    m_keyToSlot.erase(it);
    if (slot != last) {
        const Key movedKey = m_keys[last];
        m_keys[slot] = movedKey;
        m_states[slot] = m_states[last];
        m_workspaceCapabilities[slot] = m_workspaceCapabilities[last];
        m_workspaceGroups[slot] = m_workspaceGroups[last];
        m_protocolIds[slot] = std::move(m_protocolIds[last]);
        m_names[slot] = std::move(m_names[last]);
        m_coordinates[slot] = std::move(m_coordinates[last]);
        m_keyToSlot[movedKey] = static_cast<int>(slot);
    }
    m_keys.pop_back();
    m_states.pop_back();
    m_workspaceCapabilities.pop_back();
    m_workspaceGroups.pop_back();
    m_protocolIds.pop_back();
    m_names.pop_back();
    m_coordinates.pop_back();
    m_dirty = true;
}

void WorkspaceState::removeGroup(Key group)
{
    const int idx = groupIndex(group);
    if (idx >= 0) {
        m_groups.erase(m_groups.begin() + idx);
        m_groupCapabilities.erase(m_groupCapabilities.begin() + idx);
        m_dirty = true;
    }
    for (Key& assigned : m_workspaceGroups) {
        if (assigned == group) {
            assigned = 0;
            m_dirty = true;
        }
    }
}

bool WorkspaceState::commit()
{
    if (!m_dirty) {
        return false;
    }
    m_dirty = false;

    struct SortItem
    {
        int groupIndex;
        uint8_t noCoords;
        int slot;
        Key key;
    };

    const int count = static_cast<int>(m_keys.size());
    QVarLengthArray<SortItem, 32> visible;
    visible.reserve(count);
    for (int slot = 0; slot < count; ++slot) {
        const std::size_t idx = static_cast<std::size_t>(slot);
        if ((m_states[idx] & StateHidden) != 0u) {
            continue;
        }
        visible.append(SortItem{
            groupRank(m_workspaceGroups[idx]),
            m_coordinates[idx].isEmpty() ? uint8_t{1} : uint8_t{0},
            slot,
            m_keys[idx],
        });
    }

    // Order by group appearance, then coordinates (positioned before unpositioned),
    // then appearance key. Precomputed groupIndex and dense slot indices avoid
    // hash lookups and QList copies inside the sort comparator.
    std::sort(visible.begin(), visible.end(), [this](const SortItem& a, const SortItem& b) {
        if (a.groupIndex != b.groupIndex) {
            return a.groupIndex < b.groupIndex;
        }
        if (a.noCoords != b.noCoords) {
            return a.noCoords < b.noCoords;
        }
        if (a.noCoords == 0u) {
            const auto& ca = m_coordinates[static_cast<std::size_t>(a.slot)];
            const auto& cb = m_coordinates[static_cast<std::size_t>(b.slot)];
            if (ca != cb) {
                return ca < cb;
            }
        }
        return a.key < b.key;
    });

    QList<WorkspaceEntry> next;
    QHash<QString, Key> nextKeys;
    QSet<Key> nextRemovableKeys;
    next.reserve(visible.size());
    nextKeys.reserve(visible.size());
    Key activeCreateGroup = 0;
    for (const SortItem& item : std::as_const(visible)) {
        const std::size_t idx = static_cast<std::size_t>(item.slot);
        WorkspaceEntry entry;
        entry.id = m_protocolIds[idx].isEmpty() ? QStringLiteral("workspace-%1").arg(item.key) : m_protocolIds[idx];
        entry.name = m_names[idx];
        entry.active = (m_states[idx] & StateActive) != 0u;
        entry.urgent = (m_states[idx] & StateUrgent) != 0u;
        entry.canRemove = (m_workspaceCapabilities[idx] & WorkspaceCapRemove) != 0u;
        if (entry.canRemove) {
            nextRemovableKeys.insert(item.key);
        }
        if (entry.active && activeCreateGroup == 0) {
            const Key group = m_workspaceGroups[idx];
            const int gIdx = groupIndex(group);
            if (gIdx >= 0 && (m_groupCapabilities[static_cast<std::size_t>(gIdx)] & GroupCapCreateWorkspace) != 0u) {
                activeCreateGroup = group;
            }
        }
        nextKeys.insert(entry.id, item.key);
        next.append(std::move(entry));
    }

    Key nextCreateGroup = activeCreateGroup;
    if (nextCreateGroup == 0) {
        for (std::size_t i = 0; i < m_groups.size(); ++i) {
            if ((m_groupCapabilities[i] & GroupCapCreateWorkspace) != 0u) {
                nextCreateGroup = m_groups[i];
                break;
            }
        }
    }

    m_publishedKeys = std::move(nextKeys);
    m_publishedRemovableKeys = std::move(nextRemovableKeys);
    m_publishedCreateGroup = nextCreateGroup;
    m_publishedCanCreateWorkspace = (nextCreateGroup != 0);
    if (next == m_published) {
        return false;
    }
    m_published = std::move(next);
    return true;
}

bool WorkspaceState::clear()
{
    const bool hadPublished = !m_published.isEmpty();
    m_keys.clear();
    m_states.clear();
    m_workspaceCapabilities.clear();
    m_workspaceGroups.clear();
    m_protocolIds.clear();
    m_names.clear();
    m_coordinates.clear();
    m_keyToSlot.clear();
    m_groups.clear();
    m_groupCapabilities.clear();
    m_published.clear();
    m_publishedKeys.clear();
    m_publishedRemovableKeys.clear();
    m_publishedCanCreateWorkspace = false;
    m_publishedCreateGroup = 0;
    m_dirty = false;
    return hadPublished;
}

QList<WorkspaceEntry> WorkspaceState::workspaces() const
{
    return m_published;
}

bool WorkspaceState::canCreateWorkspace() const
{
    return m_publishedCanCreateWorkspace;
}

WorkspaceState::Key WorkspaceState::keyFor(const QString& id) const
{
    const Key key = m_publishedKeys.value(id, 0);
    // A workspace removed since the last commit is still published until the
    // next one, but there is nothing left to ask for.
    return m_keyToSlot.contains(key) ? key : 0;
}

WorkspaceState::Key WorkspaceState::createGroupKey() const
{
    if (m_publishedCreateGroup == 0) {
        return 0;
    }
    const int idx = groupIndex(m_publishedCreateGroup);
    if (idx < 0 || (m_groupCapabilities[static_cast<std::size_t>(idx)] & GroupCapCreateWorkspace) == 0u) {
        return 0;
    }
    return m_publishedCreateGroup;
}

bool WorkspaceState::canRemoveKey(Key workspace) const
{
    if (!m_publishedRemovableKeys.contains(workspace)) {
        return false;
    }
    const int slot = slotFor(workspace);
    return slot >= 0 && (m_workspaceCapabilities[static_cast<std::size_t>(slot)] & WorkspaceCapRemove) != 0u;
}

} // namespace PhosphorShell
