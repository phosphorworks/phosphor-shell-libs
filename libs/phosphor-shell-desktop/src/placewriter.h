// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "placefile.h"

#include <QObject>

#include <chrono>
#include <expected>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

namespace PhosphorShellDesktop {

/// Writes the places in a thread of its own, one write at a time. A disk that
/// hangs then does not stop the caller.
class PlaceWriter : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(PlaceWriter)

public:
    using Save = std::function<std::expected<QString, QString>(PlaceFile&, const PlaceBook&)>;

    struct Result
    {
        std::shared_ptr<PlaceFile> file;
        std::expected<QString, QString> outcome;
    };

    /// `save` runs in the thread.
    explicit PlaceWriter(Save save = &savePlaces, QObject* parent = nullptr);
    /// Waits for `patience`, but not a second time. A write that takes longer
    /// goes on without this object.
    ~PlaceWriter() override;

    static constexpr std::chrono::milliseconds patience{500};

    /// The caller does not touch `file` after this. Newer places for the same
    /// file replace older ones that wait.
    void write(const std::shared_ptr<PlaceFile>& file, PlaceBook book);
    /// True when no write is left. When the caller waited `patience` for one
    /// write, the next call returns at once until this write ends.
    bool wait(std::chrono::milliseconds time);
    /// What ended since the last call, in its order.
    [[nodiscard]] std::vector<Result> takeResults();

Q_SIGNALS:
    /// There are results. It comes in the thread of this object.
    void ended();

private:
    struct Shared;

    static void run(const std::shared_ptr<Shared>& shared);

    std::shared_ptr<Shared> m_shared;
    std::thread m_thread;
};

} // namespace PhosphorShellDesktop
