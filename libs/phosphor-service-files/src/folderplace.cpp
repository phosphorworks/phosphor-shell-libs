// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "folderplace.h"

#include "sourcewalk.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <optional>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <linux/magic.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

/// The fault is about the entry to replace, and not about the source of the copy.
CopyFault replacedFault(CopyFault fault)
{
    const bool isOther = fault.kind == CopyFault::Kind::Source || fault.kind == CopyFault::Kind::Changed;
    return {isOther ? CopyFault::Kind::ReplacedUnknown : fault.kind, fault.error, std::move(fault.path)};
}

/// Goes down through all that is in the entry.
std::expected<bool, CopyFault> treeHolds(const Descriptor& parent, const QByteArray& name,
                                         const std::vector<NodeId>& ids, const std::function<bool()>& shouldStop)
{
    SourceWalk walk(parent, name, std::nullopt, SourceWalk::Specials::Allow);
    for (;;) {
        if (shouldStop()) {
            return std::unexpected(CopyFault{.kind = CopyFault::Kind::Canceled});
        }
        auto item = walk.next();
        if (!item) {
            return std::unexpected(replacedFault(std::move(item.error())));
        }
        if (item->step == SourceWalk::Step::End) {
            return false;
        }
        // The same folder has the same id through each link and each mount.
        if (item->step == SourceWalk::Step::Enter && std::ranges::contains(ids, item->node.id)) {
            return true;
        }
    }
}

bool isBtrfs(const Descriptor& folder)
{
    struct statfs info{};
    return ::fstatfs(folder.get(), &info) == 0 && info.f_type == BTRFS_SUPER_MAGIC;
}

/// False when a mount surely cannot show the entry at another place. The subvolumes
/// of btrfs have other device numbers, and one can be in the other.
bool canBeOneDisk(const Descriptor& parent, const Node& entry, const OpenFolder& inner)
{
    const bool isOneDevice =
        inner.node.id.deviceMajor == entry.id.deviceMajor && inner.node.id.deviceMinor == entry.id.deviceMinor;
    return isOneDevice || (isBtrfs(parent) && isBtrfs(*inner.folder));
}

} // namespace

std::expected<bool, int> isInFolder(const Descriptor& folder, const NodeId& id)
{
    Descriptor above;
    NodeId below;
    for (int at = folder.get();; at = above.get()) {
        const auto node = nodeOf(at);
        if (!node) {
            return std::unexpected(node.error());
        }
        if (node->id == id) {
            return true;
        }
        if (above.isValid() && node->id == below) {
            return false; // the root is above itself
        }
        below = node->id;
        Descriptor next(::openat(at, "..", O_PATH | O_DIRECTORY | O_CLOEXEC));
        if (!next.isValid()) {
            return std::unexpected(errno);
        }
        above = std::move(next);
    }
}

std::expected<QByteArray, int> linkText(const Descriptor& link)
{
    QByteArray text(PATH_MAX, Qt::Uninitialized);
    const ssize_t length = ::readlinkat(link.get(), "", text.data(), size_t(text.size()));
    if (length < 0 || length == text.size()) {
        return std::unexpected(length < 0 ? errno : ENAMETOOLONG);
    }
    text.truncate(length);
    return text;
}

std::expected<QByteArray, int> presentPath(const Descriptor& folder)
{
    const QByteArray link = "/proc/self/fd/" + QByteArray::number(folder.get());
    QByteArray path(PATH_MAX, Qt::Uninitialized);
    const ssize_t length = ::readlink(link.constData(), path.data(), size_t(path.size()));
    if (length <= 0 || length == path.size()) {
        return std::unexpected(length < 0 ? errno : ENAMETOOLONG);
    }
    path.truncate(length);
    return path;
}

namespace {

/// What the path of an open entry leads to.
std::expected<NodeId, int> idAt(const QByteArray& path)
{
    const Descriptor there(::openat(AT_FDCWD, path.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
    const auto found = there.isValid() ? freshNodeOf(there.get()) : std::unexpected(errno);
    return found ? std::expected<NodeId, int>(found->id) : std::unexpected(found.error());
}

} // namespace

bool hasPlace(const Descriptor& entry, const NodeId& id)
{
    // An entry of a disk that is gone has a path too, but it leads to nothing.
    const auto path = presentPath(entry);
    return path && idAt(*path) == id;
}

bool isDeleted(const Descriptor& entry, const Node& before)
{
    // The old data of a network disk would show an entry that its server deleted.
    const auto now = entry.isValid() ? freshNodeOf(entry.get()) : std::unexpected(EBADF);
    // Some disks have no count of the links of a folder, and it is always 0 there.
    if (!now || before.links == 0) {
        return false;
    }
    // Another name of a file can be the one that went.
    return (S_ISDIR(before.mode) ? now->links == 0 : now->links < before.links) && !hasPlace(entry, now->id);
}

bool hasLastPlaceIn(const Descriptor& folder, const Descriptor& entry)
{
    auto top = presentPath(folder);
    const auto path = presentPath(entry);
    if (!top || !path) {
        return false;
    }
    if (!top->endsWith('/')) {
        *top += '/';
    }
    return path->startsWith(*top) && path->indexOf('/', top->size()) < 0;
}

TargetFolder whereIs(const Descriptor& folder)
{
    const auto node = nodeOf(folder.get());
    if (!node) {
        return TargetFolder::NotFound;
    }
    const auto path = presentPath(folder);
    const auto found = path ? idAt(*path) : std::unexpected(path.error());
    if (found == node->id) {
        return TargetFolder::Moved;
    }
    // Some disks have no count of the links of a folder, and it is always 0 there. So the text
    // of the kernel counts too. It is no proof when the path gives a read error, because a
    // folder can have such a name.
    const bool isNothing = found || found.error() == ENOENT;
    const bool isDeleted = node->links == 0 && isNothing && path && path->endsWith(" (deleted)");
    return isDeleted ? TargetFolder::Deleted : TargetFolder::NotFound;
}

std::expected<bool, CopyFault> isInEntry(const Descriptor& parent, const QByteArray& name, const Node& entry,
                                         std::span<const OpenFolder> inner, const std::function<bool()>& shouldStop)
{
    if (!S_ISDIR(entry.mode)) {
        return false;
    }
    // One look at the entry is for all of them.
    std::vector<NodeId> ids;
    for (const OpenFolder& folder : inner) {
        const auto isInside = isInFolder(*folder.folder, entry.id);
        if (!isInside) {
            return std::unexpected(CopyFault{CopyFault::Kind::ReplacedUnknown, isInside.error(), name});
        }
        if (*isInside) {
            return true;
        }
        // A bind mount can lead into the entry, and no way up shows that.
        if (!isOnMount(folder.node, entry) && canBeOneDisk(parent, entry, folder)) {
            ids.push_back(folder.node.id);
        }
    }
    return ids.empty() ? false : treeHolds(parent, name, ids, shouldStop);
}

std::expected<Node, RenameFault> checkRenameBetween(const Descriptor& from, const Descriptor& to)
{
    const QByteArray first = privateName();
    const Descriptor file(
        ::openat(from.get(), first.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    if (!file.isValid()) {
        return std::unexpected(RenameFault{errno});
    }
    const auto node = nodeOf(file.get());
    const QByteArray second = privateName();
    const auto moved = moveSeen(from.get(), first, to.get(), second);
    if (!removeOwnFile(moved ? to.get() : from.get(), moved ? second : first, file.get())) {
        // Another program can have put its own file there.
        const bool isBack = !moved || moveSeen(to.get(), second, from.get(), first);
        return std::unexpected(RenameFault{EAGAIN, isBack ? first : second});
    }
    // The disk can have stopped between the two names.
    if (!moved && !removeOwnFile(to.get(), second, file.get())) {
        return std::unexpected(RenameFault{moved.error(), second});
    }
    if (!moved || !node) {
        return std::unexpected(RenameFault{moved ? node.error() : moved.error()});
    }
    return *node;
}

std::expected<Node, RenameFault> checkSafeRename(const Descriptor& folder)
{
    return checkRenameBetween(folder, folder);
}

std::expected<void, int> syncFolder(const Descriptor& folder)
{
    // The descriptor of a target is only a place, and cannot be written.
    const Descriptor open(::openat(folder.get(), ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!open.isValid() || ::fsync(open.get()) != 0) {
        return std::unexpected(errno);
    }
    return {};
}

} // namespace PhosphorServiceFiles
