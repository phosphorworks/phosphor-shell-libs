// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "descriptor.h"
#include "entrymove.h"
#include "knownids.h"

#include <PhosphorServiceFiles/FileActions.h>

#include <QByteArray>
#include <QByteArrayList>
#include <QList>
#include <QString>

#include <expected>
#include <optional>
#include <vector>

namespace PhosphorServiceFiles {

/// An entry that got a new name. Its undo gives the old name back.
struct RenamedEntry
{
    QByteArray from;
    QByteArray to;
    NodeId id;
};

/// An entry that a rename works on. While it is open, no other entry gets its number, and
/// it tells its number after the rename.
class HeldEntry
{
public:
    HeldEntry(int folder, const QByteArray& name);

    /// What it was when it was opened.
    [[nodiscard]] const std::expected<Node, int>& node() const
    {
        return m_node;
    }
    /// True when `now`, at the old or the new name, is this entry. Its number can be another
    /// one, because some disks give each name its own.
    [[nodiscard]] bool is(const Node& now) const;
    /// True when `old`, at the old name, is another entry with the same number. Only a disk
    /// that makes the number from the name can have that.
    [[nodiscard]] bool hasLeft(const Node& old) const;

private:
    Descriptor m_file;
    std::expected<Node, int> m_node;
};

/// The problem of a rename that failed.
[[nodiscard]] ActionProblem renameProblem(const Descriptor& folder, int error, const QString& what);
/// Tells the name `now` when the entry is not at `expected`. A look tells if that is sure.
void tellNewName(ActionProblem& problem, const Descriptor& folder, const QByteArray& now, const QByteArray& expected);

/// What the undo of a rename of several entries needs.
struct RenameUndo
{
    /// Those with another name than before. The id is the one that the rename itself found.
    std::vector<RenamedEntry> entries;
    /// Of all files of the call. A disk that gives each name its own number has other ones later.
    std::vector<NodeId> callIds;
};

/// The end of a rename of several entries, as the disk shows it after the last step.
struct RenamedEntries
{
    /// Each entry that has the name `to` now, with its id there. `from` is the same name when
    /// the entry already had it. An entry of `failures` is here only when it has another name.
    std::vector<RenamedEntry> entries;
    RenameUndo undo;
    QList<FileActionFailure> failures;
    /// Of the first failure.
    FileNameError nameError = FileNameError::Empty;
};

/// Gives each entry the name `typed` and a number, in the order of `names`, which has no
/// name twice. When `typed` ends with the ending of the first entry, that ending goes away.
/// Each entry keeps its own one, after the number.
///
/// The number only goes up. Each entry gets the next one whose name is free. An entry that
/// has exactly this name keeps it. The name of another entry of `names` is never free, also
/// when that entry has a new name by then. So each entry needs only one rename, and none gets
/// the old name of another one.
///
/// When an entry is missing or is not the one of `ids`, nothing changes.
[[nodiscard]] std::expected<RenamedEntries, ActionProblem> renameNumbered(const Descriptor& folder,
                                                                          const QByteArrayList& names,
                                                                          const std::optional<KnownIds>& ids,
                                                                          const QString& typed);

/// Gives the entries their old names again.
[[nodiscard]] RenamedEntries renameBack(const Descriptor& folder, const RenameUndo& undo);

} // namespace PhosphorServiceFiles
