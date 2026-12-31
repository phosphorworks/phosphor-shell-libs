// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "descriptor.h"
#include "entrycopy.h"
#include "trashfolder.h"
#include "trashmove.h"

#include <PhosphorServiceFiles/FileActions.h>

#include <optional>

namespace PhosphorServiceFiles {

/// Moves a copy to the trash. One that another program changed since then
/// stays. Nothing is deleted. The result is empty when it worked.
[[nodiscard]] std::optional<ActionProblem> undoCopy(const Descriptor& folder, const CopiedEntry& copy,
                                                    const TrashEnvironment& environment);

struct BroughtBack
{
    bool isBack = false;
    /// It can be back in part, when the trash was emptied at the same time.
    std::optional<FileActionFailure> failure;
    /// Its path in the trash, when it is there or can be there. `FileActionFailure::isInTrash`
    /// tells if a look found it.
    QByteArray trashPath = {};
    /// It is not in the trash any more, or an `emptyTrash()` gave it a hidden name there.
    bool isOldGone = false;
    /// What the last look in the trash showed. `NotTold` also when something came back, and nobody
    /// knows if it is this entry.
    ReplacedState state = ReplacedState::NotTold;
};
/// Brings an entry back from the trash (`restoreEntry()`).
[[nodiscard]] BroughtBack bringBack(const Descriptor& folder, const TrashedEntry& entry);

} // namespace PhosphorServiceFiles
