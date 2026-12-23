// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <atomic>
#include <optional>

namespace PhosphorServiceBrightness {

/// The state of one connected external monitor, as the backend read it. A
/// monitor that did not answer has a `maxBrightness` of 0.
struct MonitorReading
{
    QString id;
    QString name;
    int brightness = 0;
    int maxBrightness = 0;
};

/// The connected outputs. Two equal values mean that a new search finds the same
/// monitors.
struct MonitorOutputs
{
    QByteArray state;
    int connected = 0;

    bool operator==(const MonitorOutputs&) const = default;
};

enum class BackendStart {
    Started,
    /// The start cannot succeed at this time, and the backend did not try it.
    NotYet,
    Failed,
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

    /// Prepare the access and search for the monitors. The worker calls this
    /// again only after `NotYet`.
    [[nodiscard]] virtual BackendStart initialize() = 0;
    /// This is quick, and works also before the start.
    [[nodiscard]] virtual MonitorOutputs outputs() = 0;
    /// Search for the monitors again. Returns false when that is not possible,
    /// and the monitors of the last search then stay.
    [[nodiscard]] virtual bool detect() = 0;
    /// Read every monitor of the last search. Returns no value when there is no
    /// list of the monitors. The function returns early when @p stopping is set.
    [[nodiscard]] virtual std::optional<QList<MonitorReading>> probe(const std::atomic_bool& stopping) = 0;
    /// Set the brightness of monitor @p id, and return the value that the
    /// monitor then has. Returns no value when the read fails.
    [[nodiscard]] virtual std::optional<int> setBrightness(const QString& id, int value) = 0;
};

} // namespace PhosphorServiceBrightness
