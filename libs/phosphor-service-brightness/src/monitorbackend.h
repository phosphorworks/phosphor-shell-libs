// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QList>
#include <QString>

#include <atomic>
#include <optional>

namespace PhosphorServiceBrightness {

/// The state of one external monitor, as the backend read it.
struct MonitorReading
{
    QString id;
    QString name;
    int brightness = 0;
    int maxBrightness = 0;
};

/**
 * @brief The blocking access to the external monitors.
 *
 * `MonitorWorker` calls every function on its own thread. Each call can take
 * seconds, and a call that hangs holds only that thread.
 */
class MonitorBackend
{
public:
    MonitorBackend() = default;
    virtual ~MonitorBackend() = default;
    Q_DISABLE_COPY_MOVE(MonitorBackend)

    /// Prepare the access. The worker calls this at most once in its life, also
    /// when it fails.
    [[nodiscard]] virtual bool initialize() = 0;
    /// Read every monitor. The function returns early when @p stopping is set.
    [[nodiscard]] virtual QList<MonitorReading> probe(const std::atomic_bool& stopping) = 0;
    /// Set the brightness of monitor @p id, and return the value that the
    /// monitor then has. Returns no value when the read fails.
    [[nodiscard]] virtual std::optional<int> setBrightness(const QString& id, int value) = 0;
};

} // namespace PhosphorServiceBrightness
