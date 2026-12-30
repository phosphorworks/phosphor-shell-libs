// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "filecalls.h"

#include <QtTypes>

#include <algorithm>
#include <ctime>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

/// The clock of a disk whose times have steps. A step ends only when the test says so,
/// so no test depends on the speed of the computer.
class StepClock
{
public:
    /// `isOneTime`: the disk has only one time for the content and for each change, as
    /// FAT does. Files that the test makes from now on are in the first step.
    void start(int seconds, bool isOneTime)
    {
        m_seconds = seconds;
        m_ticks.clear();
        m_start = now(CLOCK_REALTIME_COARSE);
        FileCalls::setStat([this, isOneTime](const QByteArray& path, struct statx& info) {
            if (m_isSameNumber && path.contains("/in/")) {
                info.stx_ino = 1;
                info.stx_btime = {};
            }
            setStep(info.stx_mtime);
            setStep(info.stx_ctime);
            if (isOneTime) {
                info.stx_ctime = info.stx_mtime;
            }
        });
    }

    /// Each file in a folder "in" gets one number and no time of birth. So a new file
    /// looks as the one that it replaced, when a disk gives the free number again.
    void setSameNumber()
    {
        m_isSameNumber = true;
    }

    /// The next step begins.
    void tick()
    {
        // A new time can be exact, and so a little later than the coarse clock.
        const qint64 tick = now(CLOCK_REALTIME);
        while (now(CLOCK_REALTIME_COARSE) <= tick) {
            ::usleep(200);
        }
        m_ticks.push_back(tick + 1);
    }

    /// The time that the disk gives now, in seconds.
    [[nodiscard]] qint64 present() const
    {
        return m_start / kSecond / m_seconds * m_seconds + qint64(m_ticks.size()) * m_seconds;
    }

private:
    /// The kernel gives the coarse time to a file that changes now, or a later one.
    static qint64 now(clockid_t clock)
    {
        timespec time{};
        ::clock_gettime(clock, &time);
        return qint64(time.tv_sec) * kSecond + time.tv_nsec;
    }

    template<typename Time>
    void setStep(Time& time) const
    {
        const qint64 real = qint64(time.tv_sec) * kSecond + time.tv_nsec;
        if (real < m_start || real > m_start + kFar || time.tv_nsec == 0) {
            return; // a program set it
        }
        const auto count = std::ranges::count_if(m_ticks, [real](qint64 tick) {
            return tick <= real;
        });
        time.tv_sec = m_start / kSecond / m_seconds * m_seconds + count * m_seconds;
        time.tv_nsec = 0;
    }

    static constexpr qint64 kSecond = 1'000'000'000;
    static constexpr qint64 kFar = 1000 * kSecond;

    int m_seconds = 1;
    qint64 m_start = 0;
    std::vector<qint64> m_ticks;
    bool m_isSameNumber = false;
};
