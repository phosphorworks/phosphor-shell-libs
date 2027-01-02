// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "copyfault.h"
#include "descriptor.h"
#include "entrymove.h"

#include <expected>
#include <functional>

#include <sys/types.h>

namespace PhosphorServiceFiles {

// The copy of one open file or folder: its content, its attributes, its rights
// and its times. The faults have no path.

struct CopyMeter
{
    /// Asked before each part of a file, 1 MiB at most.
    std::function<bool()> shouldStop;
    /// More bytes are copied. The blocks that the disk shares count too.
    std::function<void(quint64 bytes)> onBytes;
    /// More bytes are done, but they are a hole, so nothing was copied.
    std::function<void(quint64 bytes)> onHole;
};

/// Copies the content of a file into a new and empty one. The disk shares the
/// blocks when it can, and holes stay holes. The fault is `Changed` when the
/// source is not `node` any more at the end.
[[nodiscard]] std::expected<void, CopyFault> copyContent(const Descriptor& source, const Node& node,
                                                         const Descriptor& target, const CopyMeter& meter);

/// Copies the attributes of the user (`user.*`). One that the disk does not take
/// is left out.
void copyAttributes(const Descriptor& source, const Descriptor& target);

/// The open entry has an access list, which gives rights to single users and groups.
[[nodiscard]] bool hasAccessList(const Descriptor& entry);
/// The rights for a copy, which belongs to this user. They are those of the
/// source, and never more for another user:
///
/// - No setuid and no setgid.
/// - When the copy has another group, the group and the others get only what both
///   had before.
/// - A source with an access list gives rights only to its owner.
[[nodiscard]] mode_t copyRights(const Descriptor& source, const Node& node, const Descriptor& target);

/// Sets the rights and then the time of the last change. `rights` is what
/// `copyRights()` gave at the start. The user can take rights away from the source
/// during the copy, so only those count that the source still has. A disk that has
/// no rights is no fault.
[[nodiscard]] std::expected<void, CopyFault> finishCopy(const Descriptor& source, const Descriptor& target,
                                                        mode_t rights, qint64 modified);

/// Closes a file that was written. Some disks tell only here that they are full.
[[nodiscard]] std::expected<void, CopyFault> closeWritten(Descriptor& file);

/// The time as two values for `utimensat()`. The time of the last access stays.
struct CopyTimes
{
    explicit CopyTimes(qint64 modified);
    timespec values[2];
};

} // namespace PhosphorServiceFiles
