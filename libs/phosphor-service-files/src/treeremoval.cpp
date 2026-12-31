// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "treeremoval.h"

#include "folderplace.h"

#include <QString>

#include <cerrno>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <linux/magic.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

/// How often the work can look at a list with no success. A damaged disk lists
/// names that it does not find.
constexpr int kMaxLooks = 100;

/// A folder that is open to read its list and to remove what is in it.
struct WalkFolder
{
    Descriptor folder;
    NodeId id;
};

/// A folder on the way down.
struct Level
{
    QByteArray name;
    /// The folder that holds it.
    NodeId parent;
};

/// Opens a folder for its removal. `expected` is null when each folder will do.
std::expected<WalkFolder, int> enter(const Descriptor& parent, const QByteArray& name, const Node& start,
                                     const NodeId* expected)
{
    const Descriptor found(::openat(parent.get(), name.constData(), O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (!found.isValid()) {
        return std::unexpected(errno);
    }
    const auto node = nodeOf(found.get());
    if (!node) {
        return std::unexpected(node.error());
    }
    if (expected && node->id != *expected) {
        return std::unexpected(ESTALE);
    }
    if (!isOnMount(*node, start)) {
        return std::unexpected(EXDEV);
    }
    if ((node->mode & S_IRWXU) != S_IRWXU && node->owner == ::geteuid()) {
        // Through the descriptor, because a link can take the name at any time.
        // When it fails, the next calls tell why.
        const QByteArray path = "/proc/self/fd/" + QByteArray::number(found.get());
        ::chmod(path.constData(), (node->mode & 07777) | S_IRWXU);
    }
    Descriptor folder(::openat(found.get(), ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!folder.isValid()) {
        return std::unexpected(errno);
    }
    return WalkFolder{std::move(folder), node->id};
}

/// The entry itself, open so that a look can tell what an error left of it.
struct Held
{
    Descriptor entry;
    std::expected<Node, int> before = std::unexpected(EBADF);
};

/// NFS does not delete a file that is open. It gives it another name until the end.
bool canHold(const Descriptor& folder)
{
    struct statfs info{};
    return ::fstatfs(folder.get(), &info) == 0 && info.f_type != NFS_SUPER_MAGIC;
}

bool isNameFree(const Descriptor& folder, const QByteArray& name)
{
    const auto now = freshNodeAt(folder.get(), name);
    return !now && now.error() == ENOENT;
}

/// The removal of the entry itself gave this error. Nothing when the entry is deleted all the same.
/// `expected` is its id when it is not held.
std::expected<void, RemovalFault> endOf(const Descriptor& parent, const QByteArray& name, const Held& held,
                                        const NodeId& expected, RemovalFault fault)
{
    const auto now = freshNodeAt(parent.get(), name);
    if (now && now->id == (held.before ? held.before->id : expected)) {
        fault.error = fault.error == ENOENT ? ESTALE : fault.error;
        return std::unexpected(fault);
    }
    const bool hasLeft = now || now.error() == ENOENT;
    if (held.before) {
        // With more than one link, the one of another place can be the one that went.
        const bool isOnly = S_ISDIR(held.before->mode) || held.before->links == 1;
        if ((hasLeft || isOnly) && isDeleted(held.entry, *held.before)) {
            return {};
        }
        if (hasLeft && hasPlace(held.entry, held.before->id)) {
            fault.error = ESTALE;
            return std::unexpected(fault);
        }
    }
    fault.isUnknown = true;
    return std::unexpected(fault);
}

} // namespace

std::expected<void, RemovalFault> removeTree(const Descriptor& parent, const QByteArray& name, const Node& expected,
                                             const std::function<bool()>& shouldStop)
{
    bool isPartial = false;
    const auto fault = [&isPartial](int error) {
        return std::unexpected(RemovalFault{error, isPartial});
    };
    if (!S_ISDIR(expected.mode)) {
        Held held;
        if (canHold(parent)) {
            held.entry = Descriptor(::openat(parent.get(), name.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
            if (!held.entry.isValid() && errno == ENOENT) {
                return fault(ESTALE);
            }
            held.before = held.entry.isValid() ? nodeOf(held.entry.get()) : std::unexpected(errno);
        }
        if (::unlinkat(parent.get(), name.constData(), 0) == 0) {
            return {};
        }
        return endOf(parent, name, held, expected.id, {errno == EISDIR ? ESTALE : errno});
    }
    const auto start = nodeOf(parent.get());
    if (!start) {
        return fault(start.error());
    }
    auto top = enter(parent, name, *start, &expected.id);
    if (!top) {
        return fault(top.error() == ENOTDIR ? ESTALE : top.error());
    }
    WalkFolder current = std::move(*top);
    std::vector<Level> levels{{name, start->id}};

    int looks = 0;
    while (!levels.empty()) {
        if (++looks > kMaxLooks) {
            return fault(EIO);
        }
        const Listing listing = openListing(current.folder.get());
        if (!listing) {
            return fault(errno);
        }
        bool isEmpty = true;
        QByteArray inner;
        while (const char* const item = nextName(listing)) {
            if (shouldStop()) {
                return fault(ECANCELED);
            }
            isEmpty = false;
            if (::unlinkat(current.folder.get(), item, 0) == 0) {
                looks = 0;
                isPartial = true;
                continue;
            }
            if (errno == ENOENT) {
                continue;
            }
            if (const int error = errno; error != EISDIR) {
                if (!isNameFree(current.folder, item)) {
                    return fault(error);
                }
                isPartial = true;
                continue;
            }
            inner = item;
            break;
        }
        if (inner.isEmpty() && errno != 0) {
            return fault(errno); // the list has an end too early
        }
        if (!inner.isEmpty()) {
            auto next = enter(current.folder, inner, *start, nullptr);
            if (next) {
                --looks; // a deep tree is no fault
                levels.push_back({inner, current.id});
                current = std::move(*next);
            } else if (next.error() != ENOENT && next.error() != ENOTDIR) {
                return fault(next.error());
            }
            // Else another program put something in its place. The next look at
            // the list finds that.
            continue;
        }
        if (!isEmpty) {
            continue; // some disks leave names out while others are removed
        }

        // ".." is the folder that holds this one now. When another program
        // moved this folder, that is a folder with other files.
        const Level level = std::move(levels.back());
        levels.pop_back();
        const auto before = nodeOf(current.folder.get());
        Descriptor above(::openat(current.folder.get(), "..", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
        const auto node = above.isValid() ? nodeOf(above.get()) : std::unexpected(errno);
        if (!node || node->id != level.parent) {
            return fault(node ? ESTALE : node.error());
        }
        if (::unlinkat(above.get(), level.name.constData(), AT_REMOVEDIR) == 0) {
            looks = 0;
            isPartial = true;
        } else if (const int error = errno; levels.empty()) {
            return endOf(above, level.name, {std::move(current.folder), before}, expected.id, {error, isPartial});
        } else if (error != ENOENT) {
            if (!isNameFree(above, level.name)) {
                return fault(error);
            }
            looks = 0; // the folder was there
            isPartial = true;
        }
        current = {std::move(above), level.parent};
    }
    return {};
}

} // namespace PhosphorServiceFiles
