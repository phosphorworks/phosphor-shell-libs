// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionfolder.h"
#include "actionproblem.h"
#include "descriptor.h"
#include "clockwait.h"
#include "entrycopy.h"
#include "entrymove.h"
#include "replacement.h"
#include "trashmove.h"

#include <QStringList>

#include <expected>
#include <functional>
#include <optional>
#include <vector>

namespace PhosphorServiceFiles {

/// One entry to copy or to move, with what the caller found.
struct TransferPlan
{
    const CopySource& source;
    /// The name to give, before a number. Normally it is that of the source.
    QByteArray newName;
    /// The folder that holds the source.
    Node holder;
    /// The source itself.
    Node incoming;
    const CopyTarget& target;
    bool isMove = false;
    /// The user saw `incoming`, so a file that is saved in its place during the work is
    /// another one. Without it, a move to another disk takes the new file.
    bool isGivenFile = false;
    /// The numbers that the name can get. 1 is the name with no number.
    int firstNumber = 1;
    int lastNumber = kMaxNumber;
    /// The entry that has the name, when the new one replaces it.
    const OldEntry* old = nullptr;
};

struct TransferCalls
{
    const CopyProgress& progress;
    /// The entry cannot get to its place by a rename, so a copy begins now. A
    /// problem ends the work before it.
    std::function<std::optional<ActionProblem>()> beforeCopy;
    /// The program ends. Unlike `progress.meter.shouldStop`, it also stops the
    /// removal of a source.
    std::function<bool()> isEnding;
    /// For all entries of a call.
    StillClocks& stillClocks;
};

struct Transferred
{
    CopiedEntry entry;
    std::optional<TrashedEntry> replaced = {};
    /// The end is that of a copy, because all of the source stays. The undo is that of
    /// a copy too.
    bool isCopy = false;
    /// What did not go away as it should, or what happened to the source. The new entry was
    /// complete.
    std::vector<ActionProblem> problems = {};
    /// False when another program took the new entry away meanwhile.
    bool isNewThere = true;
    /// The entry that it replaced is not in the trash any more.
    bool isOldGone = false;
    /// Something was deleted that an undo cannot bring back.
    bool isFinal = false;
};

/// The notes about the hidden names that stay beside a complete entry.
[[nodiscard]] QStringList leftNotes(const CopiedEntry& entry);

/// Nothing changed, but for what `problem.reason` tells.
struct TransferFailure
{
    ActionProblem problem;
    /// Each other copy to this folder would fail in the same way.
    bool stopsEachCopy = false;
    /// See `ReplaceFailure::asksAgain`.
    bool asksAgain = false;
};

/// Copies or moves one entry.
///
/// A move is a rename. Only when the kernel says that the entry is on another
/// disk, it is a copy, and then the removal of the source (`removeSource()`).
[[nodiscard]] std::expected<Transferred, TransferFailure> transferEntry(const TransferPlan& plan, TrashMove& trash,
                                                                        const TransferCalls& calls);

} // namespace PhosphorServiceFiles
