// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "replacement.h"

#include "folderplace.h"
#include "nametext.h"
#include "trashfolder.h"

#include <cerrno>
#include <utility>
#include <vector>

#include <sys/stat.h>

namespace PhosphorServiceFiles {

std::expected<Replaced, ReplaceFailure> replaceEntry(const CopyTarget& target, const OldEntry& old, TrashMove& trash,
                                                     const ReplaceCalls& calls)
{
    if (calls.shouldStop()) {
        return std::unexpected(ReplaceFailure{.fault = {CopyFault::Kind::Canceled}});
    }
    const Compare compare = S_ISDIR(old.node.mode) ? Compare::Identity : Compare::Content;
    auto trashed = trash.move(old.name, old.node, compare);
    if (!trashed) {
        ActionProblem& problem = trashed.error();
        if (problem.error == FileActionError::SourceMissing) {
            problem.error = FileActionError::ChangedSince; // the missing one is not the source of the copy
        }
        const bool asksAgain = problem.error == FileActionError::ChangedSince && !problem.isAway;
        return std::unexpected(ReplaceFailure{.problem = std::move(problem), .asksAgain = asksAgain});
    }
    // Without a look, nobody knows that the old entry is safe. So it goes back.
    const auto given = trashed->lookError == 0
        ? calls.giveName()
        : std::unexpected(CopyFault{CopyFault::Kind::Target, trashed->lookError, old.name});
    if (!given) {
        ReplaceFailure failure{.fault = given.error()};
        if (auto restored = restoreEntry(target.folder, *trashed); !restored) {
            failure.notBack = std::move(restored.error());
            tellNotBack(*failure.notBack, *trashed);
            if (trashed->lookError != 0 && failure.notBack->error == FileActionError::ChangedSince) {
                // So the entry that went was not the old one, and nobody knows where that is.
                forgetReplaced(*failure.notBack);
                failure.notBack->reason +=
                    QLatin1String(". The new one is in the trash as ") + quotedName(pathOf(*trashed));
            }
        }
        return std::unexpected(std::move(failure));
    }
    if (findInTrash(*trashed) == InTrash::Gone) {
        return Replaced{};
    }
    return Replaced{std::move(*trashed)};
}

std::expected<bool, CopyFault> holdsTrash(const Descriptor& folder, const QByteArray& name, const Node& node,
                                          const TrashEnvironment& environment, const std::function<bool()>& shouldStop)
{
    if (!S_ISDIR(node.mode)) {
        return false;
    }
    const std::vector<TrashPlace> places = trashPlaces(environment);
    std::vector<NearestFolder> parents;
    parents.reserve(places.size()); // `inner` keeps the addresses
    std::vector<OpenFolder> inner;
    for (const TrashPlace& place : places) {
        auto parent = nearestFolder(place.parent);
        const auto parentNode = parent ? nodeOf(parent->folder.get()) : std::unexpected(parent.error());
        if (!parentNode) {
            continue; // the user cannot reach a trash there
        }
        const auto trash = nodeAt(parent->folder.get(), place.name);
        if (!trash && trash.error() == EACCES) {
            continue; // a disk that the user may not enter, such as that of the system start
        }
        // Without its parent, another folder can have the name there.
        if (trash && trash->id == node.id && parent->missing.isEmpty()) {
            return true;
        }
        parents.push_back(std::move(*parent));
        inner.push_back({&parents.back().folder, *parentNode});
    }
    return isInEntry(folder, name, node, inner, shouldStop);
}

} // namespace PhosphorServiceFiles
