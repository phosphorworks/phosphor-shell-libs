// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/SameDiskFolders.h>

#include "descriptor.h"
#include "disklooker.h"
#include "workerthreads.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QSocketNotifier>
#include <QTimer>

#include <algorithm>
#include <optional>
#include <tuple>
#include <utility>

#include <fcntl.h>
#include <poll.h>

namespace PhosphorServiceFiles {

namespace {

/// How long a disk can take for one look, and how long an old answer counts without a new one.
constexpr int kPatienceMs = 1000;
/// Many mounts can come together.
constexpr int kMountWindowMs = 100;
/// The most threads that wait for a disk. With so many, the icons that are left get no answer.
constexpr std::size_t kMaxLate = 4;

} // namespace

/// The icons, and the threads that look at them. One thread works at a time. When its disk does not answer, the thread
/// is late: it stays with this one icon, and another thread looks at the others.
class SameDiskFolders::Looks
{
public:
    explicit Looks(SameDiskFolders* owner)
        : m_owner(owner)
        , m_mounts(::openat(AT_FDCWD, "/proc/self/mountinfo", O_RDONLY | O_CLOEXEC))
        , m_askedMounts(::openat(AT_FDCWD, "/proc/self/mountinfo", O_RDONLY | O_CLOEXEC))
    {
        m_patience.setSingleShot(true);
        m_patience.setInterval(kPatienceMs);
        connect(&m_patience, &QTimer::timeout, m_owner, [this] {
            giveUp();
        });
        m_forget.setSingleShot(true);
        connect(&m_forget, &QTimer::timeout, m_owner, [this] {
            forgetOldAnswers();
        });
        m_mountWindow.setSingleShot(true);
        m_mountWindow.setInterval(kMountWindowMs);
        connect(&m_mountWindow, &QTimer::timeout, m_owner, [this] {
            lookAgain();
        });
        if (m_mounts.isValid()) {
            m_mountChanges = std::make_unique<QSocketNotifier>(m_mounts.get(), QSocketNotifier::Exception);
            connect(m_mountChanges.get(), &QSocketNotifier::activated, m_owner, [this] {
                if (!m_mountWindow.isActive()) {
                    m_mountWindow.start();
                }
            });
        }
    }
    Q_DISABLE_COPY_MOVE(Looks)
    ~Looks()
    {
        // All at once, so that the end waits only one time for the disks that hang.
        for (const Run& run : m_runs) {
            run.thread->stop();
        }
    }

    void setFolder(const QString& folder)
    {
        m_folder = folder;
        setIcons({});
    }
    [[nodiscard]] const QString& folder() const
    {
        return m_folder;
    }
    [[nodiscard]] const QByteArrayList& names() const
    {
        return m_names;
    }

    void setIcons(const std::vector<FolderRow>& icons)
    {
        const std::vector<Seen> before = std::exchange(m_icons, {});
        for (const FolderRow& icon : icons) {
            const auto old = std::ranges::find(before, icon, &Seen::icon);
            m_icons.push_back(old != before.end() ? *old : Seen{.icon = icon});
        }
        tell();
        lookAgain();
    }

private:
    struct Seen
    {
        FolderRow icon;
        bool isSameDisk = false;
        /// The answer is of the present round.
        bool isAnswered = false;
        /// The end of an answer of an earlier round. More rounds do not move it.
        QDeadlineTimer deadline = {};
    };
    struct Run
    {
        quint64 number = 0;
        /// The round of its start.
        quint64 round = 0;
        QString folder;
        std::vector<FolderRow> icons;
        /// The icon that it looks at now.
        std::size_t next = 0;
        bool isOpen = false;
        bool isLate = false;
        std::shared_ptr<std::atomic<bool>> canceled;
        std::unique_ptr<WorkerThread> thread;
    };

    [[nodiscard]] Run* runOf(quint64 number)
    {
        const auto run = std::ranges::find(m_runs, number, &Run::number);
        return run != m_runs.end() ? &*run : nullptr;
    }

    void lookAgain()
    {
        startRound();
        const QDeadlineTimer deadline(kPatienceMs);
        for (Seen& seen : m_icons) {
            if (std::exchange(seen.isAnswered, false)) {
                seen.deadline = deadline;
            }
        }
        if (!m_forget.isActive()) {
            m_forget.start(kPatienceMs);
        }
        startNext();
    }

    /// Each answer that is on its way is of the time before.
    void startRound()
    {
        ++m_round;
        std::ignore = haveMountsChanged(); // a change until now is in the new round
        for (const Run& run : m_runs) {
            *run.canceled = true; // the next thread starts when the present look has its answer
        }
    }

    void startNext()
    {
        if (!std::ranges::all_of(m_runs, &Run::isLate)) {
            return;
        }
        std::vector<FolderRow> icons;
        for (const Seen& seen : m_icons) {
            if (!seen.isAnswered && !isHeld(seen.icon)) {
                icons.push_back(seen.icon);
            }
        }
        if (icons.empty()) {
            return;
        }
        // Without the desktop folder, no thread can look at an icon.
        const bool isFolderLate = std::ranges::any_of(m_runs, [this](const Run& run) {
            return !run.isOpen && run.folder == m_folder;
        });
        if (isFolderLate || m_runs.size() >= kMaxLate) {
            return;
        }
        start(std::move(icons));
    }

    void start(std::vector<FolderRow> icons)
    {
        const quint64 number = ++m_lastNumber;
        const auto canceled = std::make_shared<std::atomic<bool>>(false);
        auto* const worker = new DiskLooker(canceled);
        connect(worker, &DiskLooker::opened, m_owner, [this, number] {
            if (Run* const run = runOf(number)) {
                run->isOpen = true;
                waitOn(*run);
            }
        });
        connect(worker, &DiskLooker::answered, m_owner, [this, number](bool isSameDisk) {
            if (Run* const run = runOf(number)) {
                take(*run, isSameDisk);
            }
        });
        connect(worker, &DiskLooker::ended, m_owner, [this, number] {
            end(number);
        });
        QMetaObject::invokeMethod(
            worker,
            [worker, folder = m_folder, home = QDir::homePath(), icons] {
                worker->look(folder, home, icons);
            },
            Qt::QueuedConnection);
        m_runs.push_back({.number = number,
                          .round = m_round,
                          .folder = m_folder,
                          .icons = std::move(icons),
                          .canceled = canceled,
                          .thread = std::make_unique<WorkerThread>(worker, QStringLiteral("disk-look"), canceled)});
        m_patience.start();
    }

    void take(Run& run, bool isSameDisk)
    {
        const FolderRow icon = run.icons[run.next++];
        waitOn(run);
        if (haveMountsChanged()) {
            startRound();
        }
        if (run.round != m_round) {
            return; // it is of the time before a change, and a new look follows
        }
        for (Seen& seen : m_icons) {
            if (seen.icon == icon) {
                seen.isSameDisk = isSameDisk;
                seen.isAnswered = true;
            }
        }
        tell();
    }

    /// Since the last question. The notifier can come after an answer from before the change.
    [[nodiscard]] bool haveMountsChanged() const
    {
        pollfd list{.fd = m_askedMounts.get(), .events = POLLPRI, .revents = 0};
        return m_askedMounts.isValid() && ::poll(&list, 1, 0) > 0;
    }

    /// The disk gave a sign of life.
    void waitOn(const Run& run)
    {
        if (!run.isLate) {
            m_patience.start();
        }
    }

    void end(quint64 number)
    {
        const Run* const run = runOf(number);
        if (!run) {
            return;
        }
        if (!run->isLate) {
            m_patience.stop();
        }
        std::erase_if(m_runs, [number](const Run& item) {
            return item.number == number;
        });
        startNext();
    }

    /// The present look takes too long.
    void giveUp()
    {
        const auto run = std::ranges::find(m_runs, false, &Run::isLate);
        if (run == m_runs.end()) {
            return;
        }
        run->isLate = true;
        *run->canceled = true;
        startNext();
    }

    /// A thread that is late works on this icon.
    [[nodiscard]] bool isHeld(const FolderRow& icon) const
    {
        return std::ranges::any_of(m_runs, [&](const Run& run) {
            return run.isOpen && run.folder == m_folder && run.next < run.icons.size() && run.icons[run.next] == icon;
        });
    }

    void forgetOldAnswers()
    {
        const QDeadlineTimer now = QDeadlineTimer::current();
        std::optional<QDeadlineTimer> next;
        for (Seen& seen : m_icons) {
            if (seen.isAnswered || !seen.isSameDisk) {
                continue;
            }
            if (seen.deadline <= now) {
                seen.isSameDisk = false;
            } else {
                next = next ? std::min(*next, seen.deadline) : seen.deadline;
            }
        }
        if (next) {
            m_forget.start(int(next->remainingTime()));
        }
        tell();
    }

    void tell()
    {
        QByteArrayList names;
        for (const Seen& seen : m_icons) {
            if (seen.isSameDisk) {
                names.append(seen.icon.name);
            }
        }
        if (std::exchange(m_names, names) != names) {
            Q_EMIT m_owner->namesChanged();
        }
    }

    SameDiskFolders* const m_owner;
    QString m_folder;
    std::vector<Seen> m_icons;
    QByteArrayList m_names;
    std::vector<Run> m_runs;
    quint64 m_lastNumber = 0;
    /// Each look at all icons is a round.
    quint64 m_round = 0;
    QTimer m_patience;
    QTimer m_forget;
    QTimer m_mountWindow;
    /// The list of the disks. The kernel tells its change on this descriptor.
    const Descriptor m_mounts;
    /// The same list for `haveMountsChanged()`, because the kernel tells each change once for an open file.
    const Descriptor m_askedMounts;
    std::unique_ptr<QSocketNotifier> m_mountChanges;
};

SameDiskFolders::SameDiskFolders(QObject* parent)
    : QObject(parent)
    , m_looks(std::make_unique<Looks>(this))
{
}

SameDiskFolders::~SameDiskFolders() = default;

QString SameDiskFolders::folder() const
{
    return m_looks->folder();
}

void SameDiskFolders::setFolder(const QString& folder)
{
    if (folder != m_looks->folder()) {
        m_looks->setFolder(folder);
        Q_EMIT folderChanged();
    }
}

QByteArrayList SameDiskFolders::names() const
{
    return m_looks->names();
}

void SameDiskFolders::look(const QByteArrayList& folderNames, const QStringList& folderIds)
{
    std::vector<FolderRow> icons;
    for (qsizetype i = 0; i < folderNames.size(); ++i) {
        icons.push_back({folderNames[i], folderIds.value(i)});
    }
    m_looks->setIcons(icons);
}

} // namespace PhosphorServiceFiles
