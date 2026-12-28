// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"
#include "entrymove.h"

#include <QByteArray>

#include <expected>
#include <functional>

#include <sys/types.h>

namespace PhosphorServiceFiles {

/// The owner that a disk shows for a new file of this user. A disk such as FAT shows
/// one owner for all entries.
struct DiskOwner
{
    /// The error is an `errno` value.
    std::expected<uid_t, int> owner;
    /// The hidden name of the test file when an entry can still have it, or empty.
    QByteArray left;
};

/// Makes an empty file in the folder for a moment.
[[nodiscard]] DiskOwner testDiskOwner(const Descriptor& folder);

/// Looks if an open folder is the one that `mkdirat()` made just now, and takes the
/// rights of the others away. Another user can have put a folder at the name. So it
/// must be empty, and it must belong to this user, or to the owner that the disk
/// shows for each entry. `ownerOnDisk` is called only for another owner. The error
/// is `ESTALE` for a folder that is not the own one.
[[nodiscard]] std::expected<void, int> checkNewFolder(const Descriptor& folder, const Node& node,
                                                      const std::function<std::expected<uid_t, int>()>& ownerOnDisk);

} // namespace PhosphorServiceFiles
