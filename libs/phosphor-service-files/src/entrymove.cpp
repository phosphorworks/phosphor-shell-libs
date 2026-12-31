// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "entrymove.h"

#include "descriptor.h"
#include "nametext.h"

#include <QRandomGenerator>

#include <cerrno>
#include <tuple>

#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

/// How many numbers `putBack()` tries.
constexpr int kMaxNumber = 1000;

constexpr char kPrivateStart[] = ".phosphor-";

qint64 nanoseconds(const struct statx_timestamp& time)
{
    return qint64(quint64(time.tv_sec) * 1'000'000'000U + time.tv_nsec);
}

std::expected<Node, int> readNode(int folder, const char* name, int flags)
{
    struct statx info{};
    if (::statx(folder, name, flags, STATX_BASIC_STATS | STATX_BTIME | STATX_MNT_ID, &info) != 0) {
        return std::unexpected(errno);
    }
    Node node;
    node.id = {info.stx_dev_major, info.stx_dev_minor, info.stx_ino,
               (info.stx_mask & STATX_BTIME) != 0 ? nanoseconds(info.stx_btime) : 0};
    node.mode = info.stx_mode;
    node.owner = info.stx_uid;
    node.group = info.stx_gid;
    node.mount = (info.stx_mask & STATX_MNT_ID) != 0 ? info.stx_mnt_id : 0;
    node.size = info.stx_size;
    node.modified = nanoseconds(info.stx_mtime);
    node.changed = nanoseconds(info.stx_ctime);
    node.links = info.stx_nlink;
    node.mountsOnUse = (info.stx_attributes & STATX_ATTR_AUTOMOUNT) != 0;
    return node;
}

bool hasSameDevice(const Node& node, const Node& other)
{
    return node.id.deviceMajor == other.id.deviceMajor && node.id.deviceMinor == other.id.deviceMinor;
}

/// True when both names lead to one entry, because the disk ignores case. Two
/// hard links of one file are two entries, and the listing has both.
bool isSameEntry(int folder, const QByteArray& from, const QByteArray& to)
{
    const auto a = nodeAt(folder, from);
    const auto b = nodeAt(folder, to);
    if (!a || !b || a->id != b->id) {
        return false;
    }
    const Listing listing = openListing(folder);
    if (!listing) {
        return false;
    }
    while (const char* const name = nextName(listing)) {
        if (to == name) {
            return false;
        }
    }
    return errno == 0;
}

} // namespace

std::expected<Node, int> nodeAt(int folder, const QByteArray& name, Links links)
{
    return readNode(folder, name.constData(), links == Links::Stay ? AT_SYMLINK_NOFOLLOW : 0);
}

std::expected<Node, int> freshNodeAt(int folder, const QByteArray& name)
{
    return readNode(folder, name.constData(), AT_SYMLINK_NOFOLLOW | AT_STATX_FORCE_SYNC);
}

std::expected<Node, int> listedNodeAt(int folder, const QByteArray& name)
{
    return readNode(folder, name.constData(), AT_SYMLINK_NOFOLLOW | AT_NO_AUTOMOUNT);
}

std::expected<Node, int> nodeOf(int descriptor)
{
    return readNode(descriptor, "", AT_EMPTY_PATH);
}

std::expected<Node, int> freshNodeOf(int descriptor)
{
    return readNode(descriptor, "", AT_EMPTY_PATH | AT_STATX_FORCE_SYNC);
}

bool canBeThere(int folder, const QByteArray& name)
{
    const auto node = freshNodeAt(folder, name);
    return node || node.error() != ENOENT;
}

bool isOnMount(const Node& node, const Node& other)
{
    if (node.mount != 0 && other.mount != 0) {
        return node.mount == other.mount;
    }
    return hasSameDevice(node, other);
}

bool isOneDisk(const Node& folder, const Node& other)
{
    return isOnMount(folder, other) && hasSameDevice(folder, other);
}

QByteArray privateName()
{
    return kPrivateStart + QByteArray::number(QRandomGenerator::system()->generate64(), 16);
}

bool isPrivateName(const QByteArray& name)
{
    return name.startsWith(kPrivateStart);
}

bool removeOwnFile(int folder, const QByteArray& name, int file)
{
    const auto own = nodeOf(file);
    // Directly before the removal, because another program can replace it in between.
    const auto now = freshNodeAt(folder, name);
    if (!now) {
        return now.error() == ENOENT;
    }
    if (!own || now->id != own->id) {
        return false;
    }
    // A disk can do it and report an error.
    return ::unlinkat(folder, name.constData(), 0) == 0 || !canBeThere(folder, name);
}

std::expected<void, int> moveNoReplace(int folder, const QByteArray& from, const QByteArray& to)
{
    return moveNoReplace(folder, from, folder, to);
}

std::expected<void, int> moveNoReplace(int fromFolder, const QByteArray& from, int toFolder, const QByteArray& to)
{
    if (::renameat2(fromFolder, from.constData(), toFolder, to.constData(), RENAME_NOREPLACE) != 0) {
        return std::unexpected(errno);
    }
    return {};
}

std::expected<void, int> moveKnown(int fromFolder, const QByteArray& from, int toFolder, const QByteArray& to,
                                   const NodeId& id)
{
    const auto moved = moveNoReplace(fromFolder, from, toFolder, to);
    // `EXDEV` comes before any change.
    if (moved || moved.error() == EXDEV || !isMoved(fromFolder, from, toFolder, to, id)) {
        return moved;
    }
    return {};
}

bool isMoved(int fromFolder, const QByteArray& from, int toFolder, const QByteArray& to, const NodeId& id)
{
    const auto after = freshNodeAt(toFolder, to);
    if (!after || after->id != id) {
        return false;
    }
    // It can also be a second hard link.
    const auto before = freshNodeAt(fromFolder, from);
    return before ? before->id != id : before.error() == ENOENT;
}

std::expected<void, int> moveSeen(int fromFolder, const QByteArray& from, int toFolder, const QByteArray& to)
{
    const auto node = freshNodeAt(fromFolder, from);
    return node ? moveKnown(fromFolder, from, toFolder, to, node->id) : moveNoReplace(fromFolder, from, toFolder, to);
}

QByteArray takeBack(int folder, const QByteArray& privateName, const QByteArray& name)
{
    if (!canBeThere(folder, privateName)) {
        return {};
    }
    // It never replaces an entry, and the look after it tells the result.
    std::ignore = moveNoReplace(folder, privateName, name);
    return canBeThere(folder, privateName) ? privateName : QByteArray();
}

std::expected<void, MoveProblem> moveEntry(int folder, const QByteArray& from, const QByteArray& to, const NodeId& id)
{
    const auto moved = moveKnown(folder, from, folder, to, id);
    if (moved) {
        return {};
    }
    if (moved.error() != EEXIST || !isSameEntry(folder, from, to)) {
        return std::unexpected(MoveProblem{moved.error(), from});
    }
    const QByteArray between = privateName();
    if (const auto first = moveKnown(folder, from, folder, between, id); !first) {
        const QByteArray left = takeBack(folder, between, from);
        return std::unexpected(MoveProblem{first.error(), left.isEmpty() ? from : left});
    }
    if (const auto second = moveKnown(folder, between, folder, to, id); !second) {
        const QByteArray back = putBack(folder, between, from);
        // The look after the rename can have failed, and this one finds the entry.
        if (back == between && isMoved(folder, between, folder, to, id)) {
            return {};
        }
        // With no sure look, the new name is the better place to search.
        const auto left = freshNodeAt(folder, back);
        return std::unexpected(MoveProblem{second.error(), !left && left.error() == ENOENT ? to : back});
    }
    return {};
}

QByteArray putBack(int folder, const QByteArray& privateName, const QByteArray& name)
{
    const auto node = nodeAt(folder, privateName);
    const NumberedName numbered = numberedName(name, node && S_ISDIR(node->mode));
    for (int number = 1; number <= kMaxNumber; ++number) {
        const QByteArray free = number == 1 ? name : numbered.withNumber(number);
        const auto moved = moveSeen(folder, privateName, folder, free);
        if (moved) {
            return free;
        }
        if (moved.error() != EEXIST) {
            break;
        }
    }
    return privateName;
}

} // namespace PhosphorServiceFiles
