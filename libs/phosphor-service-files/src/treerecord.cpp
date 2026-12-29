// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "treerecord.h"

#include <algorithm>
#include <cerrno>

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

RemovedFile removeFile(int folder, const QByteArray& name, const Node& node, const TreeRecord& record)
{
    const QByteArray aside = privateName();
    if (!moveNoReplace(folder, name, aside)) {
        return {};
    }
    const auto now = freshNodeAt(folder, aside);
    if (now && now->id == node.id && record.has(*now) && ::unlinkat(folder, aside.constData(), 0) == 0) {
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

void TreeRecord::add(const Node& node)
{
    m_entries.push_back({node.id, node.mode, node.size, node.modified, node.changed, node.links});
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
        record.add(item->node);
        if (item->step == SourceWalk::Step::Enter) {
            if (const int error = removalError(walk.folder())) {
                return refuse(error);
            }
            folders.push_back(item->node);
        }
    }
}

Removal removeRecorded(const Descriptor& parent, const QByteArray& name, const TreeRecord& record,
                       const std::function<bool()>& mayRemove, const std::function<bool()>& shouldStop)
{
    Removal removal;
    // A file that got its name again has another time of its last change.
    TreeRecord known = record;
    SourceWalk walk(parent, name, std::nullopt, SourceWalk::Specials::Allow);
    while (!shouldStop()) {
        const auto item = walk.next();
        if (item && item->step == SourceWalk::Step::End) {
            break;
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
            removed = removeFile(folder, item->name, item->node, record);
            if (!removed.isRemoved) {
                const auto now = freshNodeAt(folder, removed.leftAt.isEmpty() ? item->name : removed.leftAt);
                if (now && record.has(*now)) {
                    known.setRenamed(*now);
                }
            }
        } else {
            removed.isRemoved = removeFolder(folder, item->name, item->node);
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
        removal.isGone = !left && left.error() == ENOENT;
    }
    if (!removal.isGone && !shouldStop()) {
        removal.isRestKnown = isAllRecorded(parent, removal.leftAt.isEmpty() ? name : removal.leftAt, known);
    }
    return removal;
}

} // namespace PhosphorServiceFiles
