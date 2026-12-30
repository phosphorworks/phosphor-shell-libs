// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "folderplace.h"

#include <cerrno>
#include <climits>
#include <utility>

#include <fcntl.h>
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

TargetFolder whereIs(const Descriptor& folder)
{
    const auto node = nodeOf(folder.get());
    if (node && node->links == 0) {
        return TargetFolder::Deleted;
    }
    // A folder of a disk that is gone has a path too, but it leads to nothing.
    const auto path = presentPath(folder);
    const Descriptor there(path ? ::openat(AT_FDCWD, path->constData(), O_PATH | O_DIRECTORY | O_CLOEXEC) : -1);
    const auto found = there.isValid() ? nodeOf(there.get()) : std::unexpected(ENOENT);
    return node && found && found->id == node->id ? TargetFolder::Moved : TargetFolder::NotFound;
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
    const auto moved = moveNoReplace(folder.get(), first, second);
    if (!removeOwnFile(folder.get(), moved ? second : first, file.get())) {
        // Another program can have put its own file there.
        const bool isBack = !moved || moveNoReplace(folder.get(), second, first);
        return std::unexpected(RenameFault{EAGAIN, isBack ? first : second});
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
