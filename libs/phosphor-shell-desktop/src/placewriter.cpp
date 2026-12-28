// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "placewriter.h"

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <utility>

namespace PhosphorShellDesktop {

/// The thread can live longer than the writer, so both own this.
struct PlaceWriter::Shared
{
    struct Job
    {
        std::shared_ptr<PlaceFile> file;
        PlaceBook book;
    };

    Save save;
    std::mutex mutex;
    std::condition_variable isIdle;
    // `mutex` guards the rest.
    PlaceWriter* writer = nullptr;
    std::vector<Job> jobs;
    std::vector<Result> results;
    bool isRunning = false;
    /// How long the caller waited for the present write.
    std::chrono::nanoseconds waited{0};
    std::chrono::steady_clock::time_point writeStart;

    void startWrite()
    {
        waited = {};
        writeStart = std::chrono::steady_clock::now();
    }
};

PlaceWriter::PlaceWriter(Save save, QObject* parent)
    : QObject(parent)
    , m_shared(std::make_shared<Shared>())
{
    m_shared->save = std::move(save);
    m_shared->writer = this;
}

PlaceWriter::~PlaceWriter()
{
    const bool isOver = wait(patience);
    {
        const std::scoped_lock lock(m_shared->mutex);
        m_shared->writer = nullptr;
    }
    if (m_thread.joinable()) {
        if (isOver) {
            m_thread.join();
        } else {
            m_thread.detach();
        }
    }
}

void PlaceWriter::write(const std::shared_ptr<PlaceFile>& file, PlaceBook book)
{
    const std::scoped_lock lock(m_shared->mutex);
    const auto job = std::ranges::find(m_shared->jobs, file, &Shared::Job::file);
    if (job != m_shared->jobs.end()) {
        job->book = std::move(book);
    } else {
        m_shared->jobs.push_back({file, std::move(book)});
    }
    if (m_shared->isRunning) {
        return;
    }
    if (m_thread.joinable()) {
        m_thread.join(); // it has only its last step left, with no lock
    }
    m_shared->isRunning = true;
    m_shared->startWrite();
    m_thread = std::thread(&PlaceWriter::run, m_shared);
}

void PlaceWriter::run(const std::shared_ptr<Shared>& shared)
{
    std::unique_lock lock(shared->mutex);
    while (!shared->jobs.empty()) {
        const Shared::Job job = std::move(shared->jobs.front());
        shared->jobs.erase(shared->jobs.begin());
        lock.unlock();
        std::expected<QString, QString> outcome = shared->save(*job.file, job.book);
        lock.lock();
        shared->results.push_back({job.file, std::move(outcome)});
        shared->startWrite();
        if (shared->writer) {
            // The destructor of the writer waits for this lock.
            QMetaObject::invokeMethod(shared->writer, &PlaceWriter::ended, Qt::QueuedConnection);
        }
    }
    shared->isRunning = false;
    shared->isIdle.notify_all();
}

bool PlaceWriter::wait(std::chrono::milliseconds time)
{
    std::unique_lock lock(m_shared->mutex);
    const auto isOver = [this] {
        return !m_shared->isRunning;
    };
    if (isOver()) {
        return true;
    }
    if (m_shared->waited >= patience) {
        return false;
    }
    const auto start = std::chrono::steady_clock::now();
    if (m_shared->isIdle.wait_for(lock, time, isOver)) {
        return true;
    }
    // Another write can have started in this time.
    m_shared->waited += std::chrono::steady_clock::now() - std::max(start, m_shared->writeStart);
    return false;
}

std::vector<PlaceWriter::Result> PlaceWriter::takeResults()
{
    const std::scoped_lock lock(m_shared->mutex);
    return std::exchange(m_shared->results, {});
}

} // namespace PhosphorShellDesktop
