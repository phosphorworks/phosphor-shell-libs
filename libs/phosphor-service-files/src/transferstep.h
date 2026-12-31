// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "entrycopy.h"
#include "trashmove.h"

#include <QByteArray>

#include <optional>
#include <vector>

namespace PhosphorServiceFiles {

/// Where an entry was before a move.
struct MovedFrom
{
    /// The path of its folder.
    QByteArray folder;
    QByteArray name;
};

/// One entry that a call copied or moved into a folder.
struct TransferredEntry
{
    CopiedEntry entry;
    /// Empty for a copy.
    std::optional<MovedFrom> from;
    /// The entry that had the name before. It is in the trash.
    std::optional<TrashedEntry> replaced;
};

/// What one call copied or moved into a folder, in the order of the work.
struct Transfers
{
    /// The path of the folder.
    QByteArray folder;
    std::vector<TransferredEntry> entries;
    /// The folder itself, when the undo must refuse another one at the path.
    std::optional<NodeId> folderId = {};
};

} // namespace PhosphorServiceFiles
