// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "entrymove.h"

#include <QMutex>

#include <expected>
#include <functional>
#include <optional>
#include <vector>

namespace PhosphorServiceFiles {

/// What the undo must know about the entries that empty works on. Empty has a
/// thread of its own, and each object of the process can undo or empty.
class Removals
{
public:
    /// The one of this process. It is never destroyed, because a thread that
    /// hangs in the disk can come back during the exit.
    [[nodiscard]] static Removals& shared();

    /// An entry goes without a private name, from here to `end()`. An undo that
    /// moves it now ends before this call returns.
    void begin(const NodeId& entry);
    void end(const NodeId& entry);
    [[nodiscard]] bool isRunning(const NodeId& entry);
    /// Moves an entry back. Empty result: the entry goes just now, and the move
    /// did not run.
    [[nodiscard]] std::optional<std::expected<void, int>>
    moveBack(const NodeId& entry, const std::function<std::expected<void, int>()>& move);

    /// The entry is still there, and files of it are gone.
    void setPartial(const NodeId& entry);
    [[nodiscard]] bool isPartial(const NodeId& entry);
    /// True once for each `setPartial()`, or for more than one of them.
    [[nodiscard]] bool takePartial(const NodeId& entry);

private:
    QMutex m_mutex;
    std::vector<NodeId> m_running;
    std::vector<NodeId> m_partial;
};

} // namespace PhosphorServiceFiles
