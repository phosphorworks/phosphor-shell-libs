// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "copyfault.h"
#include "descriptor.h"
#include "entrymove.h"

#include <PhosphorServiceFiles/FileEntry.h>

#include <QByteArray>

#include <expected>
#include <functional>
#include <span>

namespace PhosphorServiceFiles {

// Where a folder is, and what its disk can promise.

/// True when `folder` is the folder with this id, or is below it. It goes up
/// from `folder`, so it does not see a way through a bind mount. The error is
/// an `errno` value.
[[nodiscard]] std::expected<bool, int> isInFolder(const Descriptor& folder, const NodeId& id);

/// The text of an open link. The error is an `errno` value.
[[nodiscard]] std::expected<QByteArray, int> linkText(const Descriptor& link);

/// The path of an open folder as the kernel knows it now, with each byte. The error is an
/// `errno` value.
[[nodiscard]] std::expected<QByteArray, int> presentPath(const Descriptor& folder);

/// The path that the kernel knows for an open entry leads to it. So it is not deleted, also
/// when it has another name or another place than before. False when nothing tells it.
[[nodiscard]] bool hasPlace(const Descriptor& entry, const NodeId& id);

/// The open entry has no name any more. `before` is what it was then. False when nothing can tell
/// it, as on a disk with no count of the links of a folder.
[[nodiscard]] bool isDeleted(const Descriptor& entry, const Node& before);

/// The open entry is directly in the folder, with any name, or was there when it was deleted. The
/// kernel keeps the last path of a deleted entry. False when that is not sure.
[[nodiscard]] bool hasLastPlaceIn(const Descriptor& folder, const Descriptor& entry);

/// Why an open folder is not at its path any more. Call it only when that is so.
[[nodiscard]] TargetFolder whereIs(const Descriptor& folder);

/// An open folder with its data.
struct OpenFolder
{
    /// Never null.
    const Descriptor* folder;
    Node node;
};

/// True when one of `inner` is the entry `name` of `parent`, or is below it, also when a
/// link or a bind mount leads to it. `entry` is what `name` is now. It can need a look at all
/// that is in the entry, which can take long and ends with `Canceled` at a stop. Each fault of
/// that look is `ReplacedUnknown` or `OtherMount`.
[[nodiscard]] std::expected<bool, CopyFault> isInEntry(const Descriptor& parent, const QByteArray& name,
                                                       const Node& entry, std::span<const OpenFolder> inner,
                                                       const std::function<bool()>& shouldStop);

/// Why the test file of a rename did not get to its end.
struct RenameFault
{
    /// An `errno` value.
    int error = 0;
    /// The hidden name of a file that stays, in one of the two folders. Else empty.
    QByteArray left = {};
};

/// Tries with a new, hidden file if the disk of a folder has a rename that
/// never replaces an entry. The error is an `errno` value, `EINVAL`, `ENOSYS`
/// or `EOPNOTSUPP` when it has none.
///
/// It gives the file as it was when it was new. Its times are the time of the disk.
[[nodiscard]] std::expected<Node, RenameFault> checkSafeRename(const Descriptor& folder);

/// Tries with a new, hidden file if a rename can go from one folder to the other.
/// The error is an `errno` value, and `EXDEV` when only a copy can do it. One mount
/// can have more than one disk, as the subvolumes of btrfs, so the mount does not
/// tell it. A file that another program puts at the hidden name stays, and gives
/// `EAGAIN`.
[[nodiscard]] std::expected<Node, RenameFault> checkRenameBetween(const Descriptor& from, const Descriptor& to);

/// Writes the list of a folder to its disk, so that a new name is there after a
/// power cut too.
[[nodiscard]] std::expected<void, int> syncFolder(const Descriptor& folder);

} // namespace PhosphorServiceFiles
