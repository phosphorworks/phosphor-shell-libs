// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"
#include "folderplace.h"
#include "treerecord.h"

#include <expected>
#include <functional>
#include <vector>

namespace PhosphorServiceFiles {

/// The disks whose clock stood still during a wait of this call.
struct StillClocks
{
    struct Disk
    {
        quint32 deviceMajor = 0;
        quint32 deviceMinor = 0;
        /// The time that it had, in nanoseconds.
        qint64 time = 0;

        [[nodiscard]] bool operator==(const Disk&) const = default;
    };
    std::vector<Disk> disks;
};

struct ClockWait
{
    /// The disk gives later times now.
    bool isLater = false;
    /// It did not do so at the first look, so the source can have changed since its record.
    bool hasPaused = false;
};

/// Waits until the disk gives later times than those of `record`, which was made
/// before the call.
///
/// The times of a disk have steps. A change in the step of an earlier one shows no new
/// time. So the content must be read only after this call. A change before the end of
/// the call is then in what is read, and each later one gives an entry a time that is
/// not the one of the record.
///
/// The clock is that of the disk, and not that of this computer: a new, hidden file in
/// `folder` tells it. The file also tests the rename that never replaces an entry
/// (`checkSafeRename()`), and its fault is that of the call.
///
/// `isLater` is false when the disk gives no later time soon, or after a stop. A change can
/// then stay unseen. So it is with a time in the future. A clock that stands still goes into
/// `still`, and the next call does not wait for it again.
[[nodiscard]] std::expected<ClockWait, RenameFault> waitForLaterTimes(const Descriptor& folder,
                                                                      const TreeRecord& record, StillClocks& still,
                                                                      const std::function<bool()>& shouldStop);

} // namespace PhosphorServiceFiles
