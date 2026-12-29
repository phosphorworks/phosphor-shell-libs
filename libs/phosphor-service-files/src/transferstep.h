// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "entrycopy.h"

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
};

/// What one call copied or moved into a folder, in the order of the work.
struct Transfers
{
    /// The path of the folder.
    QByteArray folder;
    std::vector<TransferredEntry> entries;
};

} // namespace PhosphorServiceFiles
