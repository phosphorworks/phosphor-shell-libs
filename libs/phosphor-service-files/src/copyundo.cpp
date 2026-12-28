// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "copyundo.h"

#include "actionfolder.h"
#include "nametext.h"
#include "trashmove.h"

#include <utility>

#include <sys/stat.h>

namespace PhosphorServiceFiles {

namespace {

std::expected<void, ActionProblem> undoCopy(const Descriptor& folder, const CopiedEntry& copy, TrashMove& trash)
{
    const QString what = QLatin1String("Cannot move ") + quotedName(copy.name) + QLatin1String(" to the trash");
    const auto now = nodeAt(folder.get(), copy.name);
    if (!now) {
        return std::unexpected(systemProblem(folder, now.error(), what));
    }
    // For a folder, this sees only a change of its own list. A file that changed
    // deeper goes to the trash too, and can come back.
    if (now->id != copy.node.id || now->modified != copy.node.modified || now->size != copy.node.size) {
        return std::unexpected(changedProblem(what));
    }
    const Compare compare = S_ISDIR(now->mode) ? Compare::Identity : Compare::Content;
    if (auto moved = trash.move(copy.name, *now, compare); !moved) {
        return std::unexpected(std::move(moved.error()));
    }
    return {};
}

} // namespace

std::expected<UndoneCopies, ActionProblem> undoCopies(const Copies& copies, const TrashEnvironment& environment)
{
    const auto folder = openTargetFolder(copies.folder);
    if (!folder) {
        return std::unexpected(folder.error());
    }
    TrashMove trash(*folder, environment);
    UndoneCopies undone;
    for (const CopiedEntry& copy : copies.entries) {
        if (auto done = undoCopy(*folder, copy, trash); done) {
            undone.names.append(copy.name);
        } else {
            undone.failures.append({copy.name, done.error().error, std::move(done.error().reason)});
        }
    }
    return undone;
}

} // namespace PhosphorServiceFiles
