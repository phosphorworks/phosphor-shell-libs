// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "treerecord.h"

#include "folderplace.h"

#include <algorithm>
#include <cerrno>
#include <limits>
#include <optional>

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

struct RemovedFile
{
    bool isRemoved = false;
    /// The name that a file has now, when it did not get its own one again.
    QByteArray leftAt = {};
};

/// `mayGo` is asked when the file has its hidden name, before the last look at it.
RemovedFile removeFile(int folder, const QByteArray& name, const Node& node, const TreeRecord& record,
                       const std::function<bool()>& mayGo)
{
    const QByteArray aside = privateName();
    if (!moveKnown(folder, name, folder, aside, node.id)) {
        return {false, takeBack(folder, aside, name)};
    }
    // Before the last look at the file, which must come directly before its removal.
    const bool isAllowed = mayGo();
    const auto now = freshNodeAt(folder, aside);
    if (isAllowed && now && now->id == node.id && record.has(*now) && ::unlinkat(folder, aside.constData(), 0) == 0) {
        return {true};
    }
    const QByteArray back = putBack(folder, aside, name);
    if (back == name) {
        return {};
    }
    // Another program can have taken it away.
    const auto left = nodeAt(folder, back);
    return left || left.error() != ENOENT ? RemovedFile{false, back} : RemovedFile{};
}

bool removeFolder(int folder, const QByteArray& name, const Node& node)
{
    const auto now = freshNodeAt(folder, name);
    // The call fails for a folder that is not empty.
    return now && now->id == node.id && ::unlinkat(folder, name.constData(), AT_REMOVEDIR) == 0;
}

/// The open entry has no name any more. False when nothing can tell it.
bool isDeleted(const Descriptor& entry, const Node& before)
{
    const auto now = entry.isValid() ? nodeOf(entry.get()) : std::unexpected(EBADF);
    // Some disks have no count of the links of a folder, and it is always 0 there.
    if (!now || before.links == 0) {
        return false;
    }
    // Another name of a file can be the one that went.
    return (S_ISDIR(before.mode) ? now->links == 0 : now->links < before.links) && !hasPlace(entry, now->id);
}

/// False too when a part cannot be read.
bool isAllRecorded(const Descriptor& parent, const QByteArray& name, const TreeRecord& record)
{
    SourceWalk walk(parent, name, std::nullopt, SourceWalk::Specials::Allow);
    for (;;) {
        const auto item = walk.next();
        if (!item) {
            return false;
        }
        if (item->step == SourceWalk::Step::End) {
            return true;
        }
        if (item->step != SourceWalk::Step::Leave && !record.isUnchanged(item->node)) {
            return false;
        }
    }
}

} // namespace

void TreeRecord::add(const SourceWalk::Item& item)
{
    const Node& node = item.node;
    if (m_entries.empty()) {
        m_top = node.id;
    }
    m_entries.push_back(
        {node.id, node.mode, node.size, node.modified, node.changed, node.links, item.parent, item.name});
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
            const bool isFolder = item->step == SourceWalk::Step::Enter;
            return std::unexpected(CopyFault{CopyFault::Kind::Removal, error,
                                             isFolder ? walk.pathOf({}).chopped(1) : walk.pathOf(item->name)});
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
        record.add(*item);
        if (item->step == SourceWalk::Step::Enter) {
            if (const int error = removalError(walk.folder())) {
                return refuse(error);
            }
            folders.push_back(item->node);
        }
    }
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
    bool isBlind = false;
    const auto mayGo = [&] {
        isBlind = !showsChanges();
        return !isBlind && isInside();
    };
    while (!isBlind && !shouldStop()) {
        const auto item = walk.next();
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
        const int folder = isTop ? parent.get() : walk.folder().get();
        RemovedFile removed;
        if (item->step == SourceWalk::Step::Entry) {
            removed = removeFile(folder, item->name, item->node, record, mayGo);
            if (!removed.isRemoved) {
                const auto now = freshNodeAt(folder, removed.leftAt.isEmpty() ? item->name : removed.leftAt);
                if (now && record.has(*now)) {
                    known.setRenamed(*now);
                }
            }
        } else {
            removed.isRemoved = isInside() && removeFolder(folder, item->name, item->node);
        }
        removal.hasRemoved = removal.hasRemoved || removed.isRemoved;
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
    if (!removal.isGone && !removal.isElsewhere && !removal.isLost && !shouldStop()) {
        removal.isRestKnown = isAllRecorded(parent, removal.leftAt.isEmpty() ? name : removal.leftAt, known);
    }
    return removal;
}

} // namespace PhosphorServiceFiles
