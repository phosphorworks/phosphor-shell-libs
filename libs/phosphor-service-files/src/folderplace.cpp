// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "folderplace.h"

#include <cerrno>
#include <climits>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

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
    const auto found = there.isValid() ? nodeOf(there.get()) : std::unexpected(errno);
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
    const auto now = entry.isValid() ? nodeOf(entry.get()) : std::unexpected(EBADF);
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

std::expected<Node, RenameFault> checkSafeRename(const Descriptor& folder)
{
    const QByteArray first = privateName();
    const Descriptor file(
        ::openat(folder.get(), first.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    if (!file.isValid()) {
        return std::unexpected(RenameFault{errno});
    }
    const auto node = nodeOf(file.get());
    const QByteArray second = privateName();
    const auto moved = moveSeen(folder.get(), first, folder.get(), second);
    if (!removeOwnFile(folder.get(), moved ? second : first, file.get())) {
        // Another program can have put its own file there.
        const bool isBack = !moved || moveSeen(folder.get(), second, folder.get(), first);
        return std::unexpected(RenameFault{EAGAIN, isBack ? first : second});
    }
    // The disk can have stopped between the two names.
    if (!moved && !removeOwnFile(folder.get(), second, file.get())) {
        return std::unexpected(RenameFault{moved.error(), second});
    }
    if (!moved || !node) {
        return std::unexpected(RenameFault{moved ? node.error() : moved.error()});
    }
    return *node;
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
