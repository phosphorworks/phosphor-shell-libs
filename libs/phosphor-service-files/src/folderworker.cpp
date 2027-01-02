// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "folderworker.h"

#include "approvalstore.h"
#include "mimeappsfile.h"
#include "nametext.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QMutexLocker>
#include <QSocketNotifier>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <utility>

#include <sys/inotify.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

/// The first change opens the window, and later ones do not extend it. Thus a
/// long copy shows its files while it runs.
constexpr int kChangeWindowMs = 100;
/// The window for a write into a file. A download writes all the time, and
/// only the size and the time of its row change.
constexpr int kWriteWindowMs = 1000;

constexpr uint32_t kChangeMask =
    IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_ATTRIB | IN_CLOSE_WRITE | IN_DELETE_SELF | IN_MOVE_SELF;

/// The most reads in one activation of the notifier. Events that still wait
/// activate it again.
constexpr int kMaxReads = 16;

} // namespace

FolderWorker::FolderWorker(std::shared_ptr<FolderMailbox> mailbox)
    : m_mailbox(std::move(mailbox))
    , m_scanTimer(this)
{
    m_scanTimer.setSingleShot(true);
    connect(&m_scanTimer, &QTimer::timeout, this, &FolderWorker::scan);
}

FolderWorker::~FolderWorker() = default;

void FolderWorker::setRequest(const FolderRequest& request)
{
    if (!m_paths) {
        m_paths = std::make_unique<PhosphorFsLoader::WatchedFileSet>();
        connect(m_paths.get(), &PhosphorFsLoader::WatchedFileSet::filesChanged, this, [this](const QStringList& paths) {
            if (paths.contains(m_request.userDirsFile)) {
                Q_EMIT userDirsChanged();
            }
            if (paths.contains(m_request.approvalStore)) {
                scheduleScan(0);
            }
            // The content watch tells a change of the folder itself too, and
            // has started a scan for it.
            if (paths.contains(m_request.folder) && !watchesFolderOfPath()) {
                scheduleScan(0);
            }
        });
    }
    if (request.folder != m_request.folder) {
        unwatchContent();
        m_records.clear();
    } else if (request.languages != m_request.languages) {
        m_records.clear(); // they hold names in the old language
    }
    m_request = request;
    // Before the scan, so that a change after the scan gives an event.
    QStringList paths{m_request.userDirsFile};
    if (QDir::isAbsolutePath(m_request.folder)) {
        paths.append(m_request.folder);
    }
    if (!m_request.approvalStore.isEmpty()) {
        paths.append(m_request.approvalStore);
    }
    m_paths->setPaths(paths);
    // A change after the model read the file, and before the watch.
    if (stampOfPath(m_request.userDirsFile) != m_request.userDirsStamp) {
        Q_EMIT userDirsChanged();
    }
    scan();
}

void FolderWorker::makeFolder()
{
    if (m_mailbox->canceled) {
        return;
    }
    std::error_code problem;
    if (!m_request.folder.startsWith(u'/')) {
        // It would lead to the working folder of the program. For Qt, a path such as ":/x" is absolute too.
        problem = std::make_error_code(std::errc::invalid_argument);
    } else {
        std::filesystem::create_directories(QFile::encodeName(m_request.folder).toStdString(), problem);
    }
    if (problem) {
        warn(QStringLiteral("The folder %1 cannot be made: %2")
                 .arg(m_request.folder, QString::fromStdString(problem.message())));
    }
    scan();
}

void FolderWorker::warn(const QString& problem)
{
    m_warning += (m_warning.isEmpty() ? QString() : QStringLiteral(". ")) + problem;
}

void FolderWorker::scheduleScan(int milliseconds)
{
    if (!m_scanTimer.isActive() || m_scanTimer.remainingTime() > milliseconds) {
        m_scanTimer.start(milliseconds);
    }
}

void FolderWorker::scan()
{
    m_scanTimer.stop();
    if (m_mailbox->canceled) {
        return;
    }
    FolderResult result;
    result.serial = m_request.serial;

    auto read = readFolder();
    if (!read && !m_mailbox->canceled) {
        // `m_paths` waits before it looks at a change, and reports nothing for
        // a folder that is back by then. So it looks now. When the folder
        // comes back after this, there is a report. When it is back already,
        // the second try finds it.
        m_paths->checkNow();
        m_scanTimer.stop();
        read = readFolder();
    }
    if (m_mailbox->canceled) {
        return;
    }
    if (!read) {
        m_records.clear();
        result.state = read.error().state;
        result.reason = read.error().reason;
        publish(std::move(result));
        return;
    }
    result.state = FolderState::Ready;
    result.entries.reserve(m_records.size());
    for (const ScanRecord& record : m_records) {
        result.entries.push_back(record.entry);
    }
    publish(std::move(result));
}

std::expected<void, FolderProblem> FolderWorker::readFolder()
{
    const auto folder = openFolder(m_request.folder, m_request.home);
    if (!folder) {
        unwatchContent();
        return std::unexpected(folder.error());
    }
    watchContent(*folder);
    SystemApps systemApps(m_request.appFolders);
    auto records = scanFolder(*folder, m_request.folder, m_records, m_request.languages, readStore(), systemApps,
                              m_mailbox->canceled);
    if (!records) {
        return std::unexpected(records.error());
    }
    m_records = std::move(*records);
    findApps();
    return {};
}

void FolderWorker::findApps()
{
    if (std::ranges::none_of(m_records, [](const ScanRecord& record) {
            return record.appKey.has_value();
        })) {
        return;
    }
    m_catalog.refresh(appFolderList(m_request.appFolders), m_request.languages, m_mailbox->canceled);
    QHash<AppKey, QStringList> ids;
    for (const std::vector<InstalledApp>& folder : m_catalog.folders()) {
        for (const InstalledApp& app : folder) {
            if (app.file && !app.file->isHidden) {
                ids[keyOf(*app.file)].append(decodeUtf8(app.id));
            }
        }
    }
    for (ScanRecord& record : m_records) {
        record.entry.appIds = record.appKey ? ids.value(*record.appKey) : QStringList();
    }
}

QByteArrayList FolderWorker::readStore()
{
    auto approvals = readApprovals(m_request.approvalStore);
    const QString problem = approvals ? QString() : approvals.error();
    if (std::exchange(m_storeProblem, problem) != problem && !problem.isEmpty()) {
        warn(problem);
    }
    return approvals.value_or(QByteArrayList());
}

bool FolderWorker::watchesFolderOfPath() const
{
    if (m_watch < 0) {
        return false;
    }
    const NodeStamp now = stampOfPath(m_request.folder);
    return now.device == m_watched.device && now.inode == m_watched.inode;
}

void FolderWorker::publish(FolderResult result)
{
    result.warning = std::exchange(m_warning, QString());
    {
        const QMutexLocker lock(&m_mailbox->mutex);
        if (m_mailbox->result && !m_mailbox->result->warning.isEmpty()) {
            // The model did not log it yet.
            result.warning = m_mailbox->result->warning + (result.warning.isEmpty() ? QString() : QStringLiteral(". "))
                + result.warning;
        }
        m_mailbox->result = std::move(result);
    }
    Q_EMIT resultReady();
}

void FolderWorker::watchContent(const Descriptor& folder)
{
    if (!m_inotify.isValid()) {
        m_inotify = Descriptor(::inotify_init1(IN_NONBLOCK | IN_CLOEXEC));
        if (m_inotify.isValid()) {
            m_notifier = std::make_unique<QSocketNotifier>(m_inotify.get(), QSocketNotifier::Read);
            connect(m_notifier.get(), &QSocketNotifier::activated, this, &FolderWorker::readEvents);
        }
    }
    int watch = -1;
    if (m_inotify.isValid()) {
        // Through the descriptor, so that the watch is on the folder that the
        // scan reads. A watch on a folder that has one gives the same number.
        const QByteArray path = "/proc/self/fd/" + QByteArray::number(folder.get());
        watch = ::inotify_add_watch(m_inotify.get(), path.constData(), kChangeMask | IN_MODIFY | IN_EXCL_UNLINK);
    }
    if (watch < 0) {
        if (!std::exchange(m_warned, true)) {
            warn(QStringLiteral("The changes in the folder %1 cannot be followed: %2")
                     .arg(m_request.folder, QString::fromLocal8Bit(std::strerror(errno))));
        }
    } else {
        m_warned = false;
    }
    if (watch != m_watch) {
        unwatchContent();
        m_watch = watch;
    }
    m_watched = stampOfDescriptor(folder);
}

void FolderWorker::unwatchContent()
{
    if (m_watch >= 0) {
        // It fails when the folder is gone, because its watch is gone too.
        ::inotify_rm_watch(m_inotify.get(), m_watch);
        m_watch = -1;
    }
}

void FolderWorker::readEvents()
{
    alignas(inotify_event) char buffer[16 * 1024];
    for (int i = 0; i < kMaxReads; ++i) {
        const ssize_t length = ::read(m_inotify.get(), buffer, sizeof buffer);
        if (length <= 0) {
            return;
        }
        for (ssize_t offset = 0; offset < length;) {
            inotify_event event{};
            std::memcpy(&event, buffer + offset, sizeof event);
            offset += ssize_t(sizeof event) + ssize_t(event.len);
            if ((event.mask & IN_Q_OVERFLOW) != 0) {
                scheduleScan(kChangeWindowMs);
            } else if (event.wd != m_watch) {
                continue; // of a folder that the worker does not watch now
            } else if ((event.mask & IN_IGNORED) != 0) {
                m_watch = -1;
                scheduleScan(kChangeWindowMs);
            } else {
                scheduleScan((event.mask & kChangeMask) != 0 ? kChangeWindowMs : kWriteWindowMs);
            }
        }
    }
}

} // namespace PhosphorServiceFiles
