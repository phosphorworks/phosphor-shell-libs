// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "copyfault.h"
#include "descriptor.h"
#include "entrymove.h"
#include "sourcewalk.h"

#include <QByteArray>
#include <QByteArrayList>

#include <compare>
#include <expected>
#include <functional>
#include <vector>

#include <sys/types.h>

namespace PhosphorServiceFiles {

/// What an entry and all that is in it were at one moment.
///
/// It is the only permit to delete: `removeRecorded()` takes away what is in
/// the record, and nothing else.
class TreeRecord
{
public:
    void add(const Node& node);
    /// Call it after the last `add()`.
    void close();

    /// The entry is in the record, with the same size and time. For a folder, only
    /// its identity counts, because the removal of its files changes it.
    [[nodiscard]] bool has(const Node& node) const;
    /// As `has()`, and nothing at all changed since then (`Node::changed`). A file
    /// with more hard links can only have `has()`, because the removal of another
    /// link changes it.
    [[nodiscard]] bool isUnchanged(const Node& node) const;
    /// The caller gave the entry another name, which changes only
    /// `Node::changed`. `node` is the entry after that.
    void setRenamed(const Node& node);
    /// The same entries, with no change at all.
    [[nodiscard]] bool operator==(const TreeRecord&) const = default;

private:
    struct Entry
    {
        NodeId id;
        mode_t mode = 0;
        quint64 size = 0;
        qint64 modified = 0;
        qint64 changed = 0;
        quint32 links = 1;

        [[nodiscard]] auto operator<=>(const Entry&) const = default;
    };
    /// Null when the entry is not in the record.
    [[nodiscard]] const Entry* find(const Node& node) const;

    std::vector<Entry> m_entries;
};

/// Records an entry. It changes nothing. The fault is `Removal` when this user
/// has no right to remove a part of it, so nobody starts what cannot end.
[[nodiscard]] std::expected<TreeRecord, CopyFault> recordTree(const Descriptor& parent, const QByteArray& name,
                                                              SourceWalk::Specials specials,
                                                              const std::function<bool()>& shouldStop);

/// What `removeRecorded()` did.
struct Removal
{
    /// Nothing is left at the name.
    bool isGone = false;
    /// At least one entry went.
    bool hasRemoved = false;
    /// The name of the entry itself, when it could not get its own one again. Else
    /// empty.
    QByteArray leftAt = {};
    /// The same for the entries in it, as paths from it on.
    QByteArrayList leftInside = {};
    /// All that is left is in the record, and nobody changed it. False when it cannot
    /// be read.
    bool isRestKnown = false;
};

/// Removes the entries that are in the record, from the inside out. An entry
/// that is new or that changed stays, and so does each folder above it.
///
/// Each file gets a hidden name before the last look at it. So a file that
/// takes the name of a recorded one at that moment is not removed.
///
/// `mayRemove` is asked directly before each removal. The first "no" ends it.
[[nodiscard]] Removal removeRecorded(const Descriptor& parent, const QByteArray& name, const TreeRecord& record,
                                     const std::function<bool()>& mayRemove, const std::function<bool()>& shouldStop);

} // namespace PhosphorServiceFiles
