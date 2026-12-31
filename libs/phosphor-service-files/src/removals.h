// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "entrymove.h"

#include <QMutex>
#include <QWaitCondition>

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
    /// moves it now ends before this call returns. False when an undo has marked the entry, and
    /// then no `end()` must follow.
    [[nodiscard]] bool begin(const NodeId& entry);
    void end(const NodeId& entry);
    [[nodiscard]] bool isRunning(const NodeId& entry);
    /// The name of an entry in the trash is hidden, from here to `show()`. It can come back there
    /// when the removal fails or stops. False when an undo has marked the entry, and then no
    /// `show()` must follow.
    [[nodiscard]] bool hide(const NodeId& entry);
    void show(const NodeId& entry);
    /// After `hide()`, also when `keepHidden()` came after it.
    [[nodiscard]] bool isHidden(const NodeId& entry);
    /// The entry keeps its hidden name after the removal, until `forgetHidden()`.
    void keepHidden(const NodeId& entry);
    [[nodiscard]] bool isKeptHidden(const NodeId& entry);
    /// After a removal that deleted the entry.
    void forgetHidden(const NodeId& entry);
    /// Moves an entry back. Empty result: the entry goes just now, and the move
    /// did not run.
    [[nodiscard]] std::optional<std::expected<void, int>>
    moveBack(const NodeId& entry, const std::function<std::expected<void, int>()>& move);

    /// No removal takes the entry, from here to `unmark()`. False when one works on it now. The
    /// marks are only in the memory of this process.
    [[nodiscard]] bool mark(const NodeId& entry);
    void unmark(const NodeId& entry);
    /// Returns when no undo has the entry. False when `shouldStop` ended the wait. An undo never
    /// waits for a removal, so the two cannot wait for each other.
    [[nodiscard]] bool waitForUndo(const NodeId& entry, const std::function<bool()>& shouldStop);

    /// The entry is still there, and files of it are gone.
    void setPartial(const NodeId& entry);
    [[nodiscard]] bool isPartial(const NodeId& entry);
    /// True once for each `setPartial()`, or for more than one of them.
    [[nodiscard]] bool takePartial(const NodeId& entry);

private:
    [[nodiscard]] bool claim(std::vector<NodeId>& entries, const NodeId& entry);

    QMutex m_mutex;
    QWaitCondition m_unmarked;
    std::vector<NodeId> m_marked;
    std::vector<NodeId> m_running;
    std::vector<NodeId> m_hidden;
    std::vector<NodeId> m_keptHidden;
    std::vector<NodeId> m_partial;
};

/// The mark of `Removals::mark()`, as long as the object is there.
class UndoMark
{
public:
    explicit UndoMark(const NodeId& entry);
    ~UndoMark();
    Q_DISABLE_COPY_MOVE(UndoMark)

    /// False when a removal works on the entry.
    [[nodiscard]] bool isSet() const
    {
        return m_isSet;
    }

private:
    const NodeId m_entry;
    const bool m_isSet;
};

} // namespace PhosphorServiceFiles
