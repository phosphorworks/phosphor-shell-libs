// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "descriptor.h"
#include "entrymove.h"
#include "entrytransfer.h"
#include "removals.h"
#include "transferstep.h"
#include "transfertask.h"
#include "trashfolder.h"

#include <PhosphorServiceFiles/FileActions.h>

#include <QStringList>

#include <expected>
#include <memory>
#include <optional>
#include <vector>

namespace PhosphorServiceFiles {

/// Takes back one call that copied or moved entries, in the reverse order.
///
/// - A copy goes to the trash.
/// - A move is the same move in the other direction, to the old name, with no
///   question and no number. It takes later changes of the entry with it.
/// - Then the entry that was replaced comes back from the trash. When it is not there
///   any more, the first part does not begin, and the new entry stays.
///
/// When the first part fails, the entry stays, and the replaced one stays in
/// the trash. After a cancel, the entries that did not go back are a step again.
class UndoTask : public TransferTask
{
    Q_OBJECT

public:
    UndoTask(quint64 id, FileAction action, Transfers transfers, TrashEnvironment trash, TransferStop stop);

    void run() override;

private:
    struct Entry
    {
        TransferredEntry done = {};
        /// Empty when nobody could count it before its turn.
        std::optional<Load> load = {};
        /// `load` is that of a rename.
        bool isRename = false;
        /// Keeps the old entry of a "Replace" in the trash, from the start of the call to its end.
        std::unique_ptr<UndoMark> mark = {};
    };

    /// The folder of the call. Another one at its path is a problem when the call held the folder.
    [[nodiscard]] std::expected<Descriptor, ActionProblem> openOwnFolder() const;
    /// Counts for the progress only. The old folder can be missing until a later
    /// entry is back, so its turn tells if the way back is free.
    void countFirst(Entry& entry);
    /// Takes the new entry away. Gives the reasons why it is still there.
    [[nodiscard]] std::vector<ActionProblem> takeBack(Entry& entry);
    [[nodiscard]] std::expected<Transferred, ActionProblem> moveBack(Entry& entry);
    /// A fresh look shows that the one that the undo moved away has no entry any more.
    [[nodiscard]] bool isOtherGone(const TransferredEntry& entry) const;
    [[nodiscard]] FileActionFailure failureFor(const TransferredEntry& entry, ActionProblem problem) const;
    /// The entry is back as it was, although the move reported a problem.
    [[nodiscard]] bool isAllBack(const TransferredEntry& entry, const ActionProblem& problem) const;
    /// The old entry of a "Replace" is in a trash that can bring it back, and no `emptyTrash()` works
    /// on it. Else this tells the failure.
    [[nodiscard]] bool canComeBack(Entry& entry);
    void undo(Entry& entry);
    /// The entries that did not have their turn, or whose turn was canceled.
    [[nodiscard]] UndoStep rest();
    void end(bool isCanceled);

    Transfers m_transfers;
    const TrashEnvironment m_trash;
    Descriptor m_folder;
    std::vector<Entry> m_entries;
    std::size_t m_countDone = 0;
    FileActionResult m_result;
    /// What `reason` tells beside the failures.
    QStringList m_notes;
};

} // namespace PhosphorServiceFiles
