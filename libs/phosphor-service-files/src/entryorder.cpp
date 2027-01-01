// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "entryorder.h"

#include <PhosphorNameOrder/NameCollator.h>

#include <algorithm>
#include <compare>

namespace PhosphorServiceFiles {

namespace {

/// The user has the archives among the other files, in the order of their types.
EntryKind kindInOrder(EntryKind kind)
{
    return kind == EntryKind::Archive ? EntryKind::File : kind;
}

} // namespace

bool EntryOrder::operator()(const FileEntry& a, const FileEntry& b) const
{
    const bool aIsFolder = a.kind == EntryKind::Folder;
    const bool bIsFolder = b.kind == EntryKind::Folder;
    if (foldersFirst && aIsFolder != bIsFolder) {
        return aIsFolder;
    }
    auto order = std::strong_ordering::equal;
    switch (key) {
    case SortKey::Type:
        order = kindInOrder(a.kind) <=> kindInOrder(b.kind);
        if (std::is_eq(order)) {
            order = a.mimeType.compare(b.mimeType) <=> 0;
        }
        break;
    case SortKey::Size:
        order = a.size <=> b.size;
        break;
    case SortKey::Modified:
        order = a.modified <=> b.modified;
        break;
    case SortKey::Name:
    case SortKey::Manual: // the order of new entries among themselves
        order = PhosphorNameOrder::compareNames(collator, a.label, b.label) <=> 0;
        break;
    }
    if (std::is_neq(order)) {
        return reversed ? std::is_gt(order) : std::is_lt(order);
    }
    if (const int byLabel = PhosphorNameOrder::compareNames(collator, a.label, b.label); byLabel != 0) {
        return byLabel < 0;
    }
    return a.fileName < b.fileName;
}

std::vector<bool> longestIncreasing(const std::vector<int>& ranks)
{
    // tails[n] is the index of the smallest last value of a subsequence with
    // n + 1 members.
    std::vector<int> tails;
    std::vector<int> before(ranks.size(), -1);
    for (int i = 0; i < int(ranks.size()); ++i) {
        const auto place = std::ranges::lower_bound(tails, ranks[i], {}, [&ranks](int index) {
            return ranks[index];
        });
        if (place != tails.begin()) {
            before[i] = *std::prev(place);
        }
        if (place == tails.end()) {
            tails.push_back(i);
        } else {
            *place = i;
        }
    }
    std::vector<bool> stays(ranks.size(), false);
    for (int i = tails.empty() ? -1 : tails.back(); i >= 0; i = before[i]) {
        stays[i] = true;
    }
    return stays;
}

} // namespace PhosphorServiceFiles
