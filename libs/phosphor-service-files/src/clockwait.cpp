// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "clockwait.h"

#include <QElapsedTimer>
#include <QThread>

#include <algorithm>
#include <optional>

namespace PhosphorServiceFiles {

namespace {

/// A clock with the same time for so long stands still. This is a little more than the
/// longest step.
constexpr int kLongestStepMs = 2500;
/// A time that is one step ahead needs two steps.
constexpr int kLongestWaitMs = 2 * kLongestStepMs;
/// The first look comes again soon, because most disks have steps of some milliseconds.
constexpr int kFirstPauseMs = 1;
/// A stop waits so long at most.
constexpr int kLongestPauseMs = 100;

} // namespace

std::expected<ClockWait, RenameFault> waitForLaterTimes(const Descriptor& folder, const TreeRecord& record,
                                                        StillClocks& still, const std::function<bool()>& shouldStop)
{
    QElapsedTimer sinceStart;
    sinceStart.start();
    QElapsedTimer sinceStep;
    std::optional<qint64> last;
    ClockWait wait;
    for (int pause = kFirstPauseMs;; pause = std::min(2 * pause, kLongestPauseMs)) {
        const auto now = checkSafeRename(folder);
        if (!now) {
            return std::unexpected(now.error());
        }
        const qint64 left = record.timeToLaterTimes(*now);
        if (left <= 0) {
            wait.isLater = true;
            wait.next = record.nextFarTime(*now);
            return wait;
        }
        if (now->changed != last) {
            last = now->changed;
            sinceStep.start();
        }
        const StillClocks::Disk disk{now->id.deviceMajor, now->id.deviceMinor, now->changed};
        if (std::ranges::contains(still.disks, disk)) {
            return wait;
        }
        if (sinceStep.hasExpired(kLongestStepMs)) {
            still.disks.push_back(disk);
            return wait;
        }
        if (left > kLongestStepNs + 1 || sinceStart.hasExpired(kLongestWaitMs) || shouldStop()) {
            return wait;
        }
        wait.hasPaused = true;
        QThread::msleep(pause);
    }
}

std::expected<bool, RenameFault> isStillBefore(const Descriptor& folder, const ClockWait& times)
{
    if (times.next == std::numeric_limits<qint64>::max()) {
        return true;
    }
    const auto now = checkSafeRename(folder);
    if (!now) {
        return std::unexpected(now.error());
    }
    return isFarBefore(now->changed, times.next);
}

} // namespace PhosphorServiceFiles
