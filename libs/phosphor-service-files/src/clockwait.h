// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"
#include "folderplace.h"
#include "treerecord.h"

#include <QtTypes>

#include <expected>
#include <functional>
#include <limits>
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

/// What `waitForLaterTimes()` found.
struct ClockWait
{
    /// The disk gives later times now. Each later change gives an entry a time that is not
    /// the one of the record, as long as `isStillBefore()` is true.
    bool isLater = false;
    /// It did not do so at the first look, so the source can have changed since its record.
    bool hasPaused = false;
    /// The first time of an entry that is far in the future, in nanoseconds.
    qint64 next = std::numeric_limits<qint64>::max();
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
/// then stay unseen. A clock that stands still goes into `still`, and the next call does not
/// wait for it again.
///
/// A time that is far in the future, such as that of a photo from another time zone,
/// needs no wait. But the clock can come to it before the entry goes, so ask
/// `isStillBefore()` then.
[[nodiscard]] std::expected<ClockWait, RenameFault> waitForLaterTimes(const Descriptor& folder,
                                                                      const TreeRecord& record, StillClocks& still,
                                                                      const std::function<bool()>& shouldStop);

/// False when the clock of the disk is at `ClockWait::next`, after it, or less than one
/// step before it. A change of just now can then have the time of the record. It looks
/// at the disk only when an entry has a time in the future.
[[nodiscard]] std::expected<bool, RenameFault> isStillBefore(const Descriptor& folder, const ClockWait& times);

} // namespace PhosphorServiceFiles
