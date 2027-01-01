// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellDesktop/PictureSize.h>

#include "pictureheader.h"

#include <QBuffer>
#include <QByteArray>
#include <QImageReader>
#include <QMimeDatabase>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <functional>
#include <list>
#include <mutex>
#include <utility>

#include <pthread.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace PhosphorShellDesktop {

namespace {

/// The most threads of one object at a time. Each one before the newest can hang on its disk.
constexpr int kMaxRuns = 4;
/// How long the exit of the program waits for its threads.
constexpr std::chrono::milliseconds kPatience{500};

/// The threads of all objects, for the exit of the program. `std::exit()` destroys the static objects of Qt, also while
/// a thread works, and that one would then crash the program.
class Threads
{
public:
    /// Runs the work in a new thread. False when the exit has begun, or when the system gives no thread.
    bool start(std::function<void()> work)
    {
        static std::once_flag isReady;
        std::call_once(isReady, [] {
            // An exit handler runs before the destructor of each static object that is older, so make those of Qt
            // first.
            QImageReader::supportedImageFormats();
            QMimeDatabase().mimeTypeForName(u"image/tiff"_s);
            // Only a look for a format makes the lock that Qt has for it. No reader knows these bytes.
            QByteArray bytes("no picture");
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::ReadOnly);
            QImageReader(&buffer).canRead();
            all().m_process = ::getpid();
            std::atexit([] {
                all().stopAtExit();
            });
        });
        const std::scoped_lock lock(m_mutex);
        if (m_isEnding) {
            return false;
        }
        joinEnded();
        Thread& thread = m_threads.emplace_back(std::move(work));
        // Not std::thread, which throws when there is no thread.
        if (::pthread_create(&thread.handle, nullptr, &Threads::run, &thread) != 0) {
            m_threads.pop_back();
            return false;
        }
        return true;
    }
    /// Keeps a thread of start() here for ever when the program ends.
    void holdAtExit()
    {
        if (!m_isEnding) {
            return;
        }
        {
            const std::scoped_lock lock(m_mutex);
            for (Thread& thread : m_threads) {
                if (::pthread_equal(thread.handle, ::pthread_self()) != 0) {
                    thread.state = State::Held;
                }
            }
            m_isIdle.notify_all();
        }
        while (true) {
            ::pause();
        }
    }
    /// Never destroyed, because a thread that hangs can live longer than a static object.
    static Threads& all()
    {
        static auto* const threads = new Threads;
        return *threads;
    }

private:
    enum class State {
        Works,
        /// It does no more work, but Qt still deletes its data of the thread.
        Ended,
        /// It never ends.
        Held,
    };
    struct Thread
    {
        explicit Thread(std::function<void()> itsWork)
            : work(std::move(itsWork))
        {
        }
        std::function<void()> work;
        pthread_t handle{};
        State state = State::Works;
    };

    static void* run(void* data)
    {
        auto* const thread = static_cast<Thread*>(data);
        std::exchange(thread->work, {})();
        const std::scoped_lock lock(all().m_mutex);
        thread->state = State::Ended;
        all().m_isIdle.notify_all();
        return nullptr;
    }

    /// Call it with the lock. An ended thread does not need the lock any more, so this takes no time.
    void joinEnded()
    {
        std::erase_if(m_threads, [](const Thread& thread) {
            return thread.state == State::Ended && ::pthread_join(thread.handle, nullptr) == 0;
        });
    }

    void stopAtExit()
    {
        if (::getpid() != m_process) {
            return; // a forked child has no thread
        }
        std::unique_lock lock(m_mutex);
        m_isEnding = true;
        m_isIdle.wait_for(lock, kPatience, [this] {
            return std::ranges::none_of(m_threads, [](const Thread& thread) {
                return thread.state == State::Works;
            });
        });
        joinEnded();
    }

    std::mutex m_mutex;
    std::condition_variable m_isIdle;
    /// A list, because each thread has the address of its entry.
    std::list<Thread> m_threads;
    std::atomic<bool> m_isEnding = false;
    pid_t m_process = 0;
};

} // namespace

/// What the object and its threads share. A thread that hangs can outlive the object.
struct PictureSize::Shared
{
    std::mutex mutex;
    /// Null when the object is gone.
    PictureSize* owner = nullptr;
    int runs = 0;
    /// The read whose signal counts, or 0.
    std::atomic<quint64> present = 0;
};

PictureSize::PictureSize(QObject* parent)
    : QObject(parent)
    , m_shared(std::make_shared<Shared>())
{
    m_shared->owner = this;
}

PictureSize::~PictureSize()
{
    stop();
    // A thread that still works goes on without the object.
    const std::scoped_lock lock(m_shared->mutex);
    m_shared->owner = nullptr;
}

quint64 PictureSize::read(const QString& path)
{
    m_shared->present = ++m_lastId;
    m_waiting = path;
    startWaiting();
    return m_lastId;
}

void PictureSize::stop()
{
    m_shared->present = 0;
    m_waiting.clear();
}

void PictureSize::startWaiting()
{
    if (m_waiting.isEmpty()) {
        return;
    }
    // With the lock, so that the thread counts as a run before it ends.
    const std::scoped_lock lock(m_shared->mutex);
    if (m_shared->runs >= kMaxRuns) {
        return;
    }
    if (Threads::all().start([shared = m_shared, id = m_lastId, path = m_waiting] {
            readIn(shared, id, path);
        })) {
        ++m_shared->runs;
        m_waiting.clear();
    }
}

void PictureSize::readIn(std::shared_ptr<Shared> shared, quint64 id, QString path)
{
    const QSize size = sizeOfPicture(path, maxBytes, [&shared, id] {
        Threads::all().holdAtExit();
        return shared->present != id;
    });
    Threads::all().holdAtExit();
    const std::scoped_lock lock(shared->mutex);
    --shared->runs;
    if (PictureSize* const owner = shared->owner) {
        QMetaObject::invokeMethod(
            owner,
            [owner, id, size] {
                owner->startWaiting();
                // A stop() can come while this is in the queue.
                if (id == owner->m_shared->present && size.isValid()) {
                    Q_EMIT owner->sized(id, size.width(), size.height());
                }
            },
            Qt::QueuedConnection);
    }
}

} // namespace PhosphorShellDesktop
