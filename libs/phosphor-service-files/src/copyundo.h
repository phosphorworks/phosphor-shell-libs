// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "entrycopy.h"
#include "trashfolder.h"

#include <PhosphorServiceFiles/FileActions.h>

#include <QByteArray>
#include <QByteArrayList>
#include <QList>

#include <expected>
#include <vector>

namespace PhosphorServiceFiles {

/// What one call copied into a folder.
struct Copies
{
    /// The path of the folder.
    QByteArray folder;
    std::vector<CopiedEntry> entries;
};

struct UndoneCopies
{
    QByteArrayList names;
    QList<FileActionFailure> failures;
};

/// Moves the copies to the trash. One that another program changed since then
/// stays. Nothing is deleted.
[[nodiscard]] std::expected<UndoneCopies, ActionProblem> undoCopies(const Copies& copies,
                                                                    const TrashEnvironment& environment);

} // namespace PhosphorServiceFiles
