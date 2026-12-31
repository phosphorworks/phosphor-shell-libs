// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "entrycopy.h"
#include "entrymove.h"
#include "trashmove.h"

#include <QByteArray>

#include <expected>
#include <functional>
#include <optional>

namespace PhosphorServiceFiles {

/// An entry that the user wants to replace.
struct OldEntry
{
    QByteArray name;
    /// As the question showed it.
    Node node;
};

struct Replaced
{
    /// Where the old entry is now. Empty when another program, or the user, emptied the
    /// trash already.
    std::optional<TrashedEntry> trashed;
};

/// The new entry did not get the name.
struct ReplaceFailure
{
    /// Why the old entry could not go.
    std::optional<ActionProblem> problem = {};
    /// Else the fault of `giveName`, or a cancel.
    CopyFault fault = {};
    /// Why the old entry did not get its name again. `ActionProblem::replacedAt` is its
    /// path in the trash, or it is empty when the entry is gone.
    std::optional<ActionProblem> notBack = {};
    /// The old entry is not the one of the question any more, and it has its name. So the
    /// user must decide again.
    bool asksAgain = false;
};

struct ReplaceCalls
{
    /// Gives the new entry the name of the old one. It must not replace an entry.
    std::function<std::expected<void, CopyFault>()> giveName;
    /// A cancel, until the old entry goes.
    std::function<bool()> shouldStop;
};

/// Moves the old entry to the trash, and gives its name to the new one. When that
/// fails, the old one comes back. Nothing is deleted.
///
/// The new entry must be complete before this call. Between the two steps no entry has
/// the name. When the program ends there, the old one is complete in the trash.
[[nodiscard]] std::expected<Replaced, ReplaceFailure> replaceEntry(const CopyTarget& target, const OldEntry& old,
                                                                   TrashMove& trash, const ReplaceCalls& calls);

/// True when a trash of the user is in the folder `name`, is that folder, or would be
/// made in it. For the faults and the stop, see `isInEntry()`.
[[nodiscard]] std::expected<bool, CopyFault> holdsTrash(const Descriptor& folder, const QByteArray& name,
                                                        const Node& node, const TrashEnvironment& environment,
                                                        const std::function<bool()>& shouldStop);

} // namespace PhosphorServiceFiles
