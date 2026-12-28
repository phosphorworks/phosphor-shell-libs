// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/FileEntry.h>

#include <QCollator>

#include <vector>

namespace PhosphorServiceFiles {

/// A strict order of the entries of one folder. No two names are equal, so no
/// two entries are.
struct EntryOrder
{
    const QCollator& collator;
    SortKey key = SortKey::Name;
    bool reversed = false;
    bool foldersFirst = true;

    [[nodiscard]] bool operator()(const FileEntry& a, const FileEntry& b) const;
};

/// The members of a longest increasing subsequence of `ranks`, a permutation.
/// These rows can stay where they are when the others move.
[[nodiscard]] std::vector<bool> longestIncreasing(const std::vector<int>& ranks);

} // namespace PhosphorServiceFiles
