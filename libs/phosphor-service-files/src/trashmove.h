// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "descriptor.h"
#include "entrymove.h"
#include "trashfolder.h"
#include "trashinfo.h"

#include <QByteArray>

#include <expected>
#include <optional>

namespace PhosphorServiceFiles {

class HidingWatch;

/// An entry that an action moved to the trash. Its undo brings it back.
struct TrashedEntry
{
    TrashPlace place;
    /// The name that it had.
    QByteArray name;
    /// The name in the trash.
    QByteArray trashName;
    NodeId id;
    /// The info file.
    NodeId info;
    /// The `errno` value of the last look at the entry in the trash, or 0. After an error, the
    /// entry is only probably there.
    int lookError = 0;
};

/// The path that it has in the trash.
[[nodiscard]] QByteArray pathOf(const TrashedEntry& entry);

enum class InTrash : quint8 {
    There,
    /// The trash is there, and the name in it is free, or another entry has it.
    Gone,
    /// The same, but an `emptyTrash()` of this process gave it a hidden name. It does not get its
    /// name back when that is taken.
    Hidden,
    /// The trash does not open or is on another disk, and its path does not lead to the entry. That
    /// is so when the disk of the entry is not mounted, so the entry can be there.
    NoTrash,
    /// The look failed, or an `emptyTrash()` of this process deletes it just now.
    Unknown,
};
[[nodiscard]] InTrash findInTrash(const TrashedEntry& entry);
/// Tells after a look where an entry is that did not come back. `what` is the start of the
/// sentence. `ActionProblem::replacedAt` is its path, and it is empty for `Gone` and `Hidden`.
/// `ActionProblem::replacedState` tells what the look showed.
void tellInTrash(ActionProblem& problem, const QString& what, const TrashedEntry& entry);
void tellInTrash(ActionProblem& problem, const QString& what, const TrashedEntry& entry, InTrash found);

/// For a problem of `TrashMove::move()` when the entry was not to be replaced.
void forgetReplaced(ActionProblem& problem);

/// `tellInTrash()` for the problem that `restoreEntry()` gave.
void tellNotBack(ActionProblem& problem, const TrashedEntry& entry);

enum class Compare : quint8 {
    /// It must be the same file.
    Identity,
    /// Its size and its time must be the same too.
    Content,
};

/// Moves entries of one folder to the trash. It never copies, never replaces
/// and never deletes an entry. When no trash is possible, the entry stays.
class TrashMove
{
public:
    TrashMove(const Descriptor& folder, const TrashEnvironment& environment);

    /// `expected` is what the caller found at the name. When another entry got
    /// there since then, it goes back to its name.
    [[nodiscard]] std::expected<TrashedEntry, ActionProblem> move(const QByteArray& name, const Node& expected,
                                                                  Compare compare);

private:
    [[nodiscard]] const TrashResult& trash();
    [[nodiscard]] std::expected<QByteArray, int> oldPath(const QByteArray& name) const;
    /// Gives `TrashedEntry::lookError`. `watch` is from before the move.
    [[nodiscard]] std::expected<int, ActionProblem> checkMoved(const TrashedEntry& moved, OwnInfo info,
                                                               const Node& expected, Compare compare,
                                                               const HidingWatch& watch, const QString& what) const;

    const Descriptor& m_folder;
    const TrashEnvironment& m_environment;
    /// Empty until the first entry needs it.
    std::optional<TrashResult> m_trash;
};

/// `trash.move()` for an undo, which must not promise what no look showed. The undo then has the
/// failure `canBeInTrash`.
[[nodiscard]] std::expected<void, ActionProblem>
undoToTrash(TrashMove& trash, const Descriptor& folder, const QByteArray& name, const Node& expected, Compare compare);

/// Brings an entry back to its old name. When the name is taken, the entry
/// stays in the trash.
[[nodiscard]] std::expected<void, ActionProblem> restoreEntry(const Descriptor& folder, const TrashedEntry& entry);

} // namespace PhosphorServiceFiles
