// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/NodeId.h>

#include <QByteArray>

#include <expected>

#include <sys/types.h>

namespace PhosphorServiceFiles {

// The calls that change a folder. A folder is an open one, and each name is one
// entry in it. No function follows a link that an entry is, and none
// replaces an entry. An error is an `errno` value.

struct Node
{
    NodeId id;
    mode_t mode = 0;
    uid_t owner = 0;
    gid_t group = 0;
    /// The mount that the file is on, or 0 when the kernel does not tell.
    quint64 mount = 0;
    quint64 size = 0;
    /// Nanoseconds since 1970.
    qint64 modified = 0;
    /// The last change of the content, the rights or the names. No program can
    /// set it.
    qint64 changed = 0;
    /// How many hard links the file has.
    quint32 links = 1;
    /// The kernel mounts a disk here when somebody goes into the folder, such as a second export of an NFS server. A
    /// folder of autofs does not tell this.
    bool mountsOnUse = false;
};

enum class Links : quint8 {
    Stay,
    Follow,
};

[[nodiscard]] std::expected<Node, int> nodeAt(int folder, const QByteArray& name, Links links = Links::Stay);
/// As `nodeAt()`, with a question to the server of a network disk. Its data in
/// the memory of this computer can be some seconds old.
[[nodiscard]] std::expected<Node, int> freshNodeAt(int folder, const QByteArray& name);
/// As `nodeAt()`, but it mounts no disk that is mounted only on demand. For a look at
/// each entry of a folder.
[[nodiscard]] std::expected<Node, int> listedNodeAt(int folder, const QByteArray& name);
[[nodiscard]] std::expected<Node, int> nodeOf(int descriptor);
/// As `nodeOf()`, with a question to the server of a network disk.
[[nodiscard]] std::expected<Node, int> freshNodeOf(int descriptor);
/// False when nothing has the name, and true when that is not sure.
[[nodiscard]] bool canBeThere(int folder, const QByteArray& name);

/// True when both are on one mount. Two mounts of one disk are not the same.
[[nodiscard]] bool isOnMount(const Node& node, const Node& other);
/// True when both are on one mount and one device, so that a rename can move a file between them. A subvolume of btrfs
/// is a disk of its own for that, also on the same mount.
[[nodiscard]] bool isOneDisk(const Node& folder, const Node& other);

/// A hidden name that no other program uses.
[[nodiscard]] QByteArray privateName();
/// Removes the file that this program made with the name `name` and has open as
/// `file`. The entry that another program put there stays. So does a file whose
/// identity is not sure. False when an entry can still have the name.
[[nodiscard]] bool removeOwnFile(int folder, const QByteArray& name, int file);
/// The name looks as one of `privateName()`. A file of the user can have it too.
[[nodiscard]] bool isPrivateName(const QByteArray& name);

/// Gives an entry a new name. The error is `EEXIST` when the name is taken. A
/// disk that does not know `RENAME_NOREPLACE` gives `EINVAL`, `ENOSYS` or
/// `EOPNOTSUPP`. There is no other way then, because each one can lose a file
/// of another program.
[[nodiscard]] std::expected<void, int> moveNoReplace(int folder, const QByteArray& from, const QByteArray& to);
/// The same between two folders. The error is `EXDEV` when they are on two
/// disks. Nothing is copied.
[[nodiscard]] std::expected<void, int> moveNoReplace(int fromFolder, const QByteArray& from, int toFolder,
                                                     const QByteArray& to);

struct MoveProblem
{
    int error = 0;
    /// The name of the entry after the failure.
    QByteArray leftAt = {};
};

/// As `moveNoReplace()`, for an entry that the caller knows. A disk can do a rename and report
/// an error, such as when it loses the answer of its server. A look at both names finds that.
[[nodiscard]] std::expected<void, int> moveKnown(int fromFolder, const QByteArray& from, int toFolder,
                                                 const QByteArray& to, const NodeId& id);

/// The entry has the new name and not the old one. For a rename that reported an error.
[[nodiscard]] bool isMoved(int fromFolder, const QByteArray& from, int toFolder, const QByteArray& to,
                           const NodeId& id);

/// As `moveKnown()`, for the entry that has the name now.
[[nodiscard]] std::expected<void, int> moveSeen(int fromFolder, const QByteArray& from, int toFolder,
                                                const QByteArray& to);

/// After a rename to a private name that failed. The disk can have done it, or have stopped
/// between the two names. So what has the private name gets its name again. Gives the private
/// name when an entry can still have it, and else nothing.
[[nodiscard]] QByteArray takeBack(int folder, const QByteArray& privateName, const QByteArray& name);

/// As `moveKnown()`. It can also change only the case of a name on a disk
/// that ignores case, where the kernel says that the name is taken.
[[nodiscard]] std::expected<void, MoveProblem> moveEntry(int folder, const QByteArray& from, const QByteArray& to,
                                                         const NodeId& id);

/// Gives an entry with a private name its old name again. When another program
/// took that name, the entry gets a number. Gives the name that it has now.
[[nodiscard]] QByteArray putBack(int folder, const QByteArray& privateName, const QByteArray& name);

} // namespace PhosphorServiceFiles
