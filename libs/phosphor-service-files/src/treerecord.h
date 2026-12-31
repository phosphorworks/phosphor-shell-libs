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

/// The longest step of the times of a known disk is that of FAT.
inline constexpr qint64 kLongestStepNs = 2'000'000'000;

/// A clock with the time `now` needs more than one step until `time`.
[[nodiscard]] constexpr bool isFarBefore(qint64 now, qint64 time)
{
    return time - now > kLongestStepNs;
}

/// What an entry and all that is in it were at one moment.
///
/// It is the only permit to delete: `removeRecorded()` takes away what is in
/// the record, and nothing else.
class TreeRecord
{
public:
    /// `path` is that of `SourceWalk::pathOf()`.
    void add(const SourceWalk::Item& item, const QByteArray& path);
    /// Call it after the last `add()`.
    void close();
    /// The id of the entry itself, which is the first `add()`. Empty for an empty record.
    [[nodiscard]] const NodeId& top() const
    {
        return m_top;
    }

    /// An entry with this id is in the record. It can have changed.
    [[nodiscard]] bool hasId(const NodeId& id) const;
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
    /// The entry with this path has the path `now`.
    void setPath(const QByteArray& path, const QByteArray& now);
    /// `rest` is what is left of the same entry, and a part is missing in it. A part is there when
    /// it has another place in `rest`, or when something new has its place, such as another version
    /// of a file. False when another entry has the name now.
    [[nodiscard]] bool hasMissing(const TreeRecord& rest) const;
    /// How long the clock of the disk must go on until each change of an entry gives it
    /// a time that is not in the record, in nanoseconds. 0 or less when that is so now.
    /// `clock` is a file that was new on the same disk after the last `add()`. The times
    /// of `nextFarTime()` do not count.
    [[nodiscard]] qint64 timeToLaterTimes(const Node& clock) const;
    /// The first time that the clock comes to later, and not in its next step. The
    /// greatest number when there is none.
    [[nodiscard]] qint64 nextFarTime(const Node& clock) const;
    /// The same entries at the same places, with no change at all.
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
        /// Its place, from the entry itself on. No look at one entry uses it, because the removal
        /// gives each file a hidden name. It is a path, because a disk can give a folder another id.
        QByteArray path = {};

        [[nodiscard]] auto operator<=>(const Entry&) const = default;
        /// `time` is far in the future. False for a file with more hard links, because its
        /// time of the change does not count (`isUnchanged()`).
        [[nodiscard]] bool isFar(qint64 now, qint64 time) const;
    };
    /// Null when the entry is not in the record.
    [[nodiscard]] const Entry* find(const Node& node) const;

    std::vector<Entry> m_entries;
    NodeId m_top;
};

/// Records an entry. It changes nothing. The fault is `Removal` when this user
/// has no right to remove a part of it, so nobody starts what cannot end.
[[nodiscard]] std::expected<TreeRecord, CopyFault> recordTree(const Descriptor& parent, const QByteArray& name,
                                                              SourceWalk::Specials specials,
                                                              const std::function<bool()>& shouldStop);

/// What is left of an entry with a record. All are false when it cannot be read.
struct Rest
{
    bool isRead = false;
    /// All of it is in the record, and nobody changed it.
    bool isRecorded = false;
    /// A part of the record is not there (`TreeRecord::hasMissing()`).
    bool hasMissing = false;
    TreeRecord entries = {};
};

/// Looks at what is left of the entry `name`. Another program can change it at the same time, so
/// a part is missing only when a second look does not find it too.
[[nodiscard]] Rest lookAtRest(const Descriptor& parent, const QByteArray& name, const TreeRecord& known,
                              const std::function<bool()>& shouldStop);

/// What `removeRecorded()` did.
struct Removal
{
    /// The entry is gone. Another program can have deleted the last part of it.
    bool isGone = false;
    /// The name is free, but the entry is there: it has another name or another place.
    bool isElsewhere = false;
    /// The name is free or cannot be read, and the disk tells neither a deletion nor another
    /// place.
    bool isLost = false;
    /// At least one entry went, or nothing finds it after its removal failed. Another program
    /// can have deleted it.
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

/// An entry that was open before the copy.
struct OpenEntry
{
    const Descriptor& file;
    /// What it was then. An empty one is in no record.
    Node node;
};

/// Removes the entries that are in the record, from the inside out. An entry
/// that is new or that changed stays, and so does each folder above it.
///
/// Each file gets a hidden name before the last look at it. So a file that
/// takes the name of a recorded one at that moment is not removed.
///
/// A folder that another program, or another action, moves out of the entry keeps what
/// it has. So does the entry when it gets another place itself. `entry` tells that case from
/// a deletion, also when the entry goes before the first look here.
///
/// `mayRemove` is asked directly before each removal. `showsChanges` is asked for each
/// file, directly before the last look at it: the disk still gives each change a time that
/// is not in the record. The first "no" of one of them ends the removal.
[[nodiscard]] Removal removeRecorded(const Descriptor& parent, const QByteArray& name, const OpenEntry& entry,
                                     const TreeRecord& record, const std::function<bool()>& mayRemove,
                                     const std::function<bool()>& showsChanges,
                                     const std::function<bool()>& shouldStop);

} // namespace PhosphorServiceFiles
