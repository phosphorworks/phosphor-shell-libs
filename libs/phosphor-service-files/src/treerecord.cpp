// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "treerecord.h"

#include "folderplace.h"
#include "removalend.h"

#include <algorithm>
#include <cerrno>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

/// The `errno` value that says why entries of a folder cannot be removed, or 0.
int removalError(const Descriptor& folder)
{
    return ::faccessat(folder.get(), ".", W_OK | X_OK, AT_EACCESS) == 0 ? 0 : errno;
}

/// In a folder such as `/tmp`, only the owner of an entry can remove it.
bool isHeld(const Node& folder, const Node& entry)
{
    const uid_t user = ::geteuid();
    return (folder.mode & S_ISVTX) != 0 && user != 0 && folder.owner != user && entry.owner != user;
}

struct RemovedEntry
{
    bool isRemoved = false;
    /// No look finds it, and the disk does not show a deletion.
    bool isLost = false;
    /// The name that a file has now, or can have, when it did not get its own one again.
    QByteArray leftAt = {};
};

/// What is left of the entry `name` when its removal failed or did not start.
RemovedEntry lookAfter(const Descriptor& folder, const QByteArray& name, const Held& held, const NodeId& id)
{
    const auto end = endOf(folder, name, held, id, {});
    return {.isRemoved = end.has_value(), .isLost = !end && end.error().isUnknown};
}

/// `mayGo` is asked when the file has its hidden name, before the last look at it.
RemovedEntry removeFile(const Descriptor& parent, const QByteArray& name, const Node& node, const Held& held,
                        const TreeRecord& record, const std::function<bool()>& mayGo)
{
    const int folder = parent.get();
    const QByteArray aside = privateName();
    if (!moveKnown(folder, name, folder, aside, node.id)) {
        return {.leftAt = takeBack(folder, aside, name)};
    }
    // Before the last look at the file, which must come directly before its removal.
    const bool isAllowed = mayGo();
    const auto now = freshNodeAt(folder, aside);
    const bool isIt = now && now->id == node.id;
    if (isAllowed && isIt && record.has(*now) && ::unlinkat(folder, aside.constData(), 0) == 0) {
        return {.isRemoved = true};
    }
    const QByteArray back = putBack(folder, aside, name);
    if (back == name) {
        return {};
    }
    // The disk can have done it with an error, and another program can have deleted the file. The open
    // entry tells nothing about another one that had the hidden name, such as a new version.
    RemovedEntry end = isIt ? lookAfter(parent, back, held, node.id) : RemovedEntry{};
    if (!end.isRemoved && canBeThere(folder, back)) {
        end.leftAt = back;
    }
    return end;
}

RemovedEntry removeFolder(const Descriptor& parent, const QByteArray& name, const Node& node, const Held& held)
{
    const auto now = freshNodeAt(parent.get(), name);
    if (!now || now->id != node.id) {
        return {};
    }
    if (::unlinkat(parent.get(), name.constData(), AT_REMOVEDIR) == 0) {
        return {.isRemoved = true};
    }
    // A folder that is not empty is still there.
    const bool isFull = errno == ENOTEMPTY || errno == EEXIST;
    return isFull ? RemovedEntry{} : lookAfter(parent, name, held, node.id);
}

/// One walk through what is left.
Rest lookOnce(const Descriptor& parent, const QByteArray& name, const TreeRecord& known,
              const std::function<bool()>& shouldStop)
{
    SourceWalk walk(parent, name, std::nullopt, SourceWalk::Specials::Allow);
    TreeRecord rest;
    bool isRecorded = true;
    int depth = 0;
    while (!shouldStop()) {
        const auto item = walk.next();
        if (!item) {
            // Another program took this one just now, and the walk goes on. No other fault tells
            // what is there.
            if (item.error().kind != CopyFault::Kind::Source || item.error().error != ENOENT) {
                return {};
            }
            isRecorded = false;
            continue;
        }
        switch (item->step) {
        case SourceWalk::Step::Leave:
            --depth;
            continue;
        case SourceWalk::Step::End:
            // A walk that ends in a folder did not see the rest.
            if (depth != 0) {
                return {};
            }
            rest.close();
            return {.isRead = true,
                    .isRecorded = isRecorded,
                    .hasMissing = known.hasMissing(rest),
                    .entries = std::move(rest)};
        case SourceWalk::Step::Enter:
            ++depth;
            break;
        case SourceWalk::Step::Entry:
            break;
        }
        isRecorded = isRecorded && known.isUnchanged(item->node);
        rest.add(*item, walk.pathOf(*item));
    }
    return {};
}

} // namespace

void TreeRecord::add(const SourceWalk::Item& item, const QByteArray& path)
{
    const Node& node = item.node;
    if (m_entries.empty()) {
        m_top = node.id;
    }
    m_entries.push_back({node.id, node.mode, node.size, node.modified, node.changed, node.links, path});
}

void TreeRecord::close()
{
    std::ranges::sort(m_entries);
}

const TreeRecord::Entry* TreeRecord::find(const Node& node) const
{
    const auto found = std::ranges::lower_bound(m_entries, node.id, {}, &Entry::id);
    return found != m_entries.end() && found->id == node.id ? &*found : nullptr;
}

bool TreeRecord::hasId(const NodeId& id) const
{
    return std::ranges::binary_search(m_entries, id, {}, &Entry::id);
}

bool TreeRecord::has(const Node& node) const
{
    const Entry* const found = find(node);
    if (!found || (found->mode & S_IFMT) != (node.mode & S_IFMT)) {
        return false;
    }
    return S_ISDIR(node.mode) || (found->size == node.size && found->modified == node.modified);
}

bool TreeRecord::isUnchanged(const Node& node) const
{
    const Entry* const found = find(node);
    return has(node) && (S_ISDIR(node.mode) || found->links > 1 || found->changed == node.changed);
}

void TreeRecord::setRenamed(const Node& node)
{
    for (Entry& entry : m_entries) {
        if (entry.id == node.id) {
            entry.changed = node.changed;
        }
    }
}

void TreeRecord::setPath(const QByteArray& path, const QByteArray& now)
{
    for (Entry& entry : m_entries) {
        if (entry.path == path) {
            entry.path = now;
        }
    }
}

bool TreeRecord::hasMissing(const TreeRecord& rest) const
{
    if (rest.m_top != m_top) {
        return false;
    }
    struct Place
    {
        QByteArray path;
        NodeId id;

        [[nodiscard]] auto operator<=>(const Place&) const = default;
    };
    const auto placesOf = [](const TreeRecord& record) {
        std::vector<Place> places;
        places.reserve(record.m_entries.size());
        for (const Entry& entry : record.m_entries) {
            places.emplace_back(entry.path, entry.id);
        }
        std::ranges::sort(places);
        return places;
    };
    const std::vector<Place> all = placesOf(*this);
    const std::vector<Place> left = placesOf(rest);
    // The recorded entries that are not at their places, and the entries that are new at theirs.
    std::vector<Place> moved;
    std::vector<Place> other;
    std::ranges::set_difference(all, left, std::back_inserter(moved));
    std::ranges::set_difference(left, all, std::back_inserter(other));
    const auto otherAt = [&other](const QByteArray& path) {
        const auto found = std::ranges::lower_bound(other, path, {}, &Place::path);
        return found != other.end() && found->path == path ? found - other.begin() : std::ptrdiff_t(-1);
    };
    // One entry of `other` counts for one recorded entry only. First, each one is the recorded entry
    // with its id. When two hard links can have it, it is the one whose old place is free.
    std::ranges::partition(moved, [&](const Place& place) {
        return otherAt(place.path) < 0;
    });
    std::map<NodeId, std::vector<std::ptrdiff_t>> byId;
    for (std::size_t at = 0; at < other.size(); ++at) {
        byId[other[at].id].push_back(std::ptrdiff_t(at));
    }
    std::vector<bool> isUsed(other.size());
    std::erase_if(moved, [&](const Place& place) {
        const auto found = byId.find(place.id);
        if (found == byId.end() || found->second.empty()) {
            return false;
        }
        isUsed[std::size_t(found->second.back())] = true;
        found->second.pop_back();
        return true;
    });
    // Then, a new entry at the place of a recorded one is its new version.
    return std::ranges::any_of(moved, [&](const Place& place) {
        const std::ptrdiff_t at = otherAt(place.path);
        return at < 0 || isUsed[std::size_t(at)];
    });
}

bool TreeRecord::Entry::isFar(qint64 now, qint64 time) const
{
    return (S_ISDIR(mode) || links <= 1) && isFarBefore(now, time);
}

qint64 TreeRecord::nextFarTime(const Node& clock) const
{
    qint64 next = std::numeric_limits<qint64>::max();
    for (const Entry& entry : m_entries) {
        // The time of the content counts too. In the moment when a file gets its hidden name,
        // only that time can show a save.
        if (entry.isFar(clock.changed, entry.changed)) {
            next = std::min(next, entry.changed);
        }
        if (entry.isFar(clock.modified, entry.modified)) {
            next = std::min(next, entry.modified);
        }
    }
    return next;
}

qint64 TreeRecord::timeToLaterTimes(const Node& clock) const
{
    qint64 left = 0;
    for (const Entry& entry : m_entries) {
        // A save gets another time than one that is far in the future (`nextFarTime()`). The two
        // times of a disk can have different steps.
        if (!entry.isFar(clock.changed, entry.changed)) {
            left = std::max(left, entry.changed - clock.changed + 1);
        }
        if (!entry.isFar(clock.modified, entry.modified)) {
            left = std::max(left, entry.modified - clock.modified + 1);
        }
    }
    return left;
}

std::expected<TreeRecord, CopyFault> recordTree(const Descriptor& parent, const QByteArray& name,
                                                SourceWalk::Specials specials, const std::function<bool()>& shouldStop)
{
    TreeRecord record;
    SourceWalk walk(parent, name, std::nullopt, specials);
    const auto top = nodeOf(parent.get());
    if (!top) {
        return std::unexpected(CopyFault{CopyFault::Kind::Source, top.error(), name});
    }
    if (const int error = removalError(parent)) {
        return std::unexpected(CopyFault{CopyFault::Kind::Removal, error, name});
    }
    std::vector<Node> folders{*top};
    for (;;) {
        if (shouldStop()) {
            return std::unexpected(CopyFault{CopyFault::Kind::Canceled});
        }
        auto item = walk.next();
        if (!item) {
            return std::unexpected(std::move(item.error()));
        }
        const auto refuse = [&](int error) {
            return std::unexpected(CopyFault{CopyFault::Kind::Removal, error, walk.pathOf(*item)});
        };
        switch (item->step) {
        case SourceWalk::Step::Leave:
            folders.pop_back();
            continue;
        case SourceWalk::Step::End:
            record.close();
            return record;
        case SourceWalk::Step::Enter:
        case SourceWalk::Step::Entry:
            break;
        }
        // The top of a disk has a name here, and only an unmount takes it away.
        if (folders.size() == 1 && !isOnMount(item->node, *top)) {
            return std::unexpected(CopyFault{CopyFault::Kind::OtherMount, 0, name});
        }
        if (isHeld(folders.back(), item->node)) {
            return refuse(EPERM);
        }
        record.add(*item, walk.pathOf(*item));
        if (item->step == SourceWalk::Step::Enter) {
            if (const int error = removalError(walk.folder())) {
                return refuse(error);
            }
            folders.push_back(item->node);
        }
    }
}

Rest lookAtRest(const Descriptor& parent, const QByteArray& name, const TreeRecord& known,
                const std::function<bool()>& shouldStop)
{
    Rest first = lookOnce(parent, name, known, shouldStop);
    if (!first.hasMissing) {
        return first;
    }
    // A part that got another name or another folder during the look can be missing in it.
    const Rest second = lookOnce(parent, name, known, shouldStop);
    if (second.isRead) {
        return second;
    }
    first.isRecorded = false;
    return first;
}

Removal removeRecorded(const Descriptor& parent, const QByteArray& name, const OpenEntry& entry,
                       const TreeRecord& record, const std::function<bool()>& mayRemove,
                       const std::function<bool()>& showsChanges, const std::function<bool()>& shouldStop)
{
    Removal removal;
    // A file that got its name again has another time of its last change.
    TreeRecord known = record;
    SourceWalk walk(parent, name, std::nullopt, SourceWalk::Specials::Allow);
    // Another entry can have had the name when it was opened.
    std::optional<Node> top = record.has(entry.node) ? std::optional(entry.node) : std::nullopt;
    // The walk works with open folders, and an open folder can get another place.
    const auto isInside = [&] {
        if (!walk.folder().isValid()) {
            return true; // the entry itself, which is found by its name
        }
        const auto now = freshNodeAt(parent.get(), name);
        return now && top && now->id == top->id && isInFolder(walk.folder(), top->id).value_or(false);
    };
    // The parts that no look found after their removal failed.
    std::vector<NodeId> lost;
    bool isBlind = false;
    const auto mayGo = [&] {
        isBlind = !showsChanges();
        return !isBlind && isInside();
    };
    while (!isBlind && !shouldStop()) {
        auto item = walk.next();
        if (item && item->step == SourceWalk::Step::End) {
            break;
        }
        if (item && !top) {
            top = item->node;
        }
        if (!item || item->step == SourceWalk::Step::Enter || !record.isUnchanged(item->node)) {
            continue;
        }
        if (!mayRemove()) {
            break;
        }
        const bool isTop = !walk.folder().isValid();
        const Descriptor& folder = isTop ? parent : walk.folder();
        // The walk opened it before the look, so it is that entry.
        const Held held{std::move(item->file), item->node};
        RemovedEntry removed;
        if (item->step == SourceWalk::Step::Entry) {
            removed = removeFile(folder, item->name, item->node, held, record, mayGo);
            if (!removed.isRemoved) {
                const auto now = freshNodeAt(folder.get(), removed.leftAt.isEmpty() ? item->name : removed.leftAt);
                if (now && record.has(*now)) {
                    known.setRenamed(*now);
                }
            }
        } else if (isInside()) {
            removed = removeFolder(folder, item->name, item->node, held);
        }
        removal.hasRemoved = removal.hasRemoved || removed.isRemoved;
        // For the entry itself, the last look tells it.
        if (removed.isLost && !isTop) {
            lost.push_back(item->node.id);
        }
        if (!removed.leftAt.isEmpty()) {
            known.setPath(walk.pathOf(*item), walk.pathOf(removed.leftAt));
        }
        if (isTop) {
            removal.isGone = removed.isRemoved;
            removal.leftAt = removed.leftAt;
        } else if (!removed.leftAt.isEmpty()) {
            const QByteArray path = walk.pathOf(removed.leftAt);
            removal.leftInside.append(path.sliced(path.indexOf('/') + 1));
        }
    }
    if (!removal.isGone && removal.leftAt.isEmpty()) {
        const auto left = nodeAt(parent.get(), name);
        const bool isFree = !left && left.error() == ENOENT;
        removal.isGone = isFree && top && isDeleted(entry.file, *top);
        // After a read error of the name, it can be there.
        const bool hasAny = left || (top && hasPlace(entry.file, top->id));
        removal.isElsewhere = isFree && !removal.isGone && hasAny;
        removal.isLost = !removal.isGone && !hasAny;
    }
    Rest rest;
    if (!removal.isGone && !removal.isElsewhere && !removal.isLost) {
        rest = lookAtRest(parent, removal.leftAt.isEmpty() ? name : removal.leftAt, known, shouldStop);
    }
    removal.isRestKnown = rest.isRecorded;
    // Nobody may take the source for the whole one while a part of it is lost. When nothing reads
    // the rest, each lost part counts.
    const bool hasLost = std::ranges::any_of(lost, [&rest](const NodeId& id) {
        return !rest.entries.hasId(id);
    });
    removal.hasRemoved = removal.hasRemoved || rest.hasMissing || hasLost;
    return removal;
}

} // namespace PhosphorServiceFiles
