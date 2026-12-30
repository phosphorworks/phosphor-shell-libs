// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "folderplace.h"

#include <cerrno>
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
