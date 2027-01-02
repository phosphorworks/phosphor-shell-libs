// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "appcatalog.h"
#include "folderscan.h"

#include <PhosphorServiceFiles/FileEntry.h>

#include <PhosphorFsLoader/WatchedFileSet.h>

#include <QList>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QTimer>

#include <atomic>
#include <expected>
#include <memory>
#include <optional>
#include <vector>

class QSocketNotifier;

namespace PhosphorServiceFiles {

/// What to read. The model takes it from the environment in its own thread.
struct FolderRequest
{
    /// Counts the requests of one model.
    quint64 serial = 0;
    QString folder;
    QString home;
    /// The file that names the folder.
    QString userDirsFile;
    /// The stamp of that file from before the model read it.
    NodeStamp userDirsStamp;
    QList<QByteArray> languages;
    /// The store of the allowed apps, or empty.
    QString approvalStore;
    AppFolders appFolders;
};

struct FolderResult
{
    quint64 serial = 0;
    FolderState state = FolderState::Loading;
    QString reason;
    std::vector<FileEntry> entries;
    /// A fault for the log. The model logs it, because a message from another
    /// thread is not safe with each message handler (such as that of QtTest).
    QString warning;
};

/// What the model and its worker share.
struct FolderMailbox
{
    QMutex mutex;
    /// The newest result that the model has not taken. A newer one replaces it.
    std::optional<FolderResult> result;
    /// The model is gone. A scan ends at the next entry.
    std::atomic<bool> canceled = false;
};

/// Reads and watches the folder, in a thread of its own.
///
/// Two watches work together. `WatchedFileSet` follows the path: a folder
/// that appears, goes away or gets other rights, a link that leads to another
/// folder, a change of `user-dirs.dirs`, and a change of the store of the
/// allowed apps. `WatchedDirectorySet` is not used,
/// because it refuses to watch the desktop folder of the user, as it does with
/// each folder of user files, and logs a warning at each scan. So one inotify
/// watch follows the content. It also sees a write into a file, which a watch
/// of QFileSystemWatcher on the folder does not.
class FolderWorker : public QObject
{
    Q_OBJECT

public:
    explicit FolderWorker(std::shared_ptr<FolderMailbox> mailbox);
    ~FolderWorker() override;

    void setRequest(const FolderRequest& request);
    /// Makes the folder of the request, with the folders above it, and reads it.
    void makeFolder();

Q_SIGNALS:
    /// The mailbox has a result.
    void resultReady();
    /// The file that names the folder changed.
    void userDirsChanged();

private:
    /// Adds a fault for the log to the next result.
    void warn(const QString& problem);
    void scheduleScan(int milliseconds);
    void scan();
    /// Opens, watches and reads the folder into `m_records`.
    [[nodiscard]] std::expected<void, FolderProblem> readFolder();
    /// Sets `appIds` of each app link. It reads the application folders only
    /// when there is one.
    void findApps();
    /// True when the content watch is on the folder that the path names now.
    [[nodiscard]] bool watchesFolderOfPath() const;
    /// Reads the store of the allowed apps. A store with a fault allows nothing.
    [[nodiscard]] QByteArrayList readStore();
    void publish(FolderResult result);
    void watchContent(const Descriptor& folder);
    void unwatchContent();
    void readEvents();

    const std::shared_ptr<FolderMailbox> m_mailbox;
    FolderRequest m_request;
    std::vector<ScanRecord> m_records;
    AppCatalog m_catalog;
    /// Made in the thread of the worker, because its timers cannot move.
    std::unique_ptr<PhosphorFsLoader::WatchedFileSet> m_paths;
    QTimer m_scanTimer;
    Descriptor m_inotify;
    /// The watch of the content in `m_inotify`, or -1.
    int m_watch = -1;
    /// The folder of `m_watch`.
    NodeStamp m_watched;
    std::unique_ptr<QSocketNotifier> m_notifier;
    /// The faults for the log, which go with the next result.
    QString m_warning;
    /// The fault of the watch is told once until a watch works again.
    bool m_warned = false;
    /// The last fault of the store of the allowed apps that was told.
    QString m_storeProblem;
};

} // namespace PhosphorServiceFiles
