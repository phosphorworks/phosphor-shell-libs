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
};
/// Brings an entry back from the trash (`restoreEntry()`).
[[nodiscard]] BroughtBack bringBack(const Descriptor& folder, const TrashedEntry& entry);

} // namespace PhosphorServiceFiles
