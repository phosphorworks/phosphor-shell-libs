// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "transferundo.h"

#include "entrymove.h"
#include "nametext.h"
#include "removals.h"

#include <utility>

#include <sys/stat.h>

namespace PhosphorServiceFiles {

std::optional<ActionProblem> undoCopy(const Descriptor& folder, const CopiedEntry& copy,
                                      const TrashEnvironment& environment)
{
    const QString what = QLatin1String("Cannot move ") + quotedName(copy.name) + QLatin1String(" to the trash");
    const auto now = nodeAt(folder.get(), copy.name);
    if (!now) {
        return systemProblem(folder, now.error(), what);
    }
    // For a folder, this sees only a change of its own list. A file that changed
    // deeper goes to the trash too, and can come back.
    if (now->id != copy.node.id || now->modified != copy.node.modified || now->size != copy.node.size) {
        return changedProblem(what);
    }
    const Compare compare = S_ISDIR(now->mode) ? Compare::Identity : Compare::Content;
    TrashMove trash(folder, environment);
    if (auto moved = undoToTrash(trash, folder, copy.name, *now, compare); !moved) {
        return std::move(moved.error());
    }
    return std::nullopt;
}

BroughtBack bringBack(const Descriptor& folder, const TrashedEntry& entry)
{
    if (auto restored = restoreEntry(folder, entry); !restored) {
        ActionProblem& problem = restored.error();
        return {false, FileActionFailure{entry.name, problem.error, std::move(problem.reason)}};
    }
    if (Removals::shared().takePartial(entry.id)) {
        return {true,
                FileActionFailure{entry.name,
                                  FileActionError::PartlyRemoved,
                                  quotedName(entry.name)
                                      + QLatin1String(" is back, but the trash was emptied in part, and files"
                                                      " of it are gone"),
                                  true,
                                  FileOutcome::NewPartial,
                                  false,
                                  {}}};
    }
    return {true, std::nullopt};
}

} // namespace PhosphorServiceFiles
