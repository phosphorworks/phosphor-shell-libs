// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QtTypes>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>

namespace PhosphorServiceFiles {

/// Gives the result of the worker for one drag to a thread that waits for it. The worker never
/// waits here: it takes the lock only to write the result.
class KeyGate
{
public:
    /// The next drag. It has no result yet.
    void start(quint64 id)
    {
        const std::lock_guard lock(m_mutex);
        m_id = id;
        m_result.reset();
    }
    /// The result of this drag, one time. An empty key means that there is none.
    void open(quint64 id, const QByteArray& key)
    {
        {
            const std::lock_guard lock(m_mutex);
            if (id != m_id || m_result) {
                return;
            }
            m_result = key;
        }
        m_changed.notify_all();
    }
    /// Nothing when the time is over. The clock is the monotonic one, so a change of the time of the
    /// computer does not make the wait longer.
    [[nodiscard]] std::optional<QByteArray> wait(std::chrono::steady_clock::time_point until)
    {
        std::unique_lock lock(m_mutex);
        m_changed.wait_until(lock, until, [this] {
            return m_result.has_value();
        });
        return m_result;
    }

private:
    std::mutex m_mutex;
    std::condition_variable m_changed;
    quint64 m_id = 0;
    std::optional<QByteArray> m_result;
};

} // namespace PhosphorServiceFiles
