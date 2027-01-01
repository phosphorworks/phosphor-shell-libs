// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "folderscan.h"

#include "approvalkey.h"
#include "desktopfile.h"
#include "entrymove.h"
#include "filecontent.h"
#include "filetype.h"
#include "nametext.h"

#include <PhosphorServiceFiles/FileName.h>
#include <PhosphorServiceFiles/FileType.h>

#include <QDir>
#include <QFile>
#include <QHash>
#include <QMimeDatabase>

#include <algorithm>
#include <cerrno>
#include <limits>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

constexpr qint64 kNanosecondsPerSecond = 1'000'000'000;

/// A file that changed less than this before the scan can change again with
/// the same time.
constexpr qint64 kSettleNanoseconds = kNanosecondsPerSecond;

/// How often the scan looks at an entry that changes at the same time.
constexpr int kMaxLooks = 3;

/// A file system can hold a time that nanoseconds in 64 bits cannot.
qint64 nanoseconds(const timespec& time)
{
    constexpr qint64 limit = std::numeric_limits<qint64>::max() / kNanosecondsPerSecond - 1;
    return qBound(-limit, qint64(time.tv_sec), limit) * kNanosecondsPerSecond + qint64(time.tv_nsec);
}

bool isSameNode(const struct stat& a, const struct stat& b)
{
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

struct Look
{
    struct stat info{};
    /// Empty when no look found the data and the id of one file.
    NodeId id;
};

/// The data of an entry and its id come from two calls, and the entry can change between
/// them. Then the row is read again, so that it has the data of the file with this id.
/// The error is an `errno` value of the first call.
std::expected<Look, int> lookAt(int folder, const char* name)
{
    // The id of the look before.
    NodeId last;
    for (int look = 1;; ++look) {
        Look found;
        if (::fstatat(folder, name, &found.info, AT_SYMLINK_NOFOLLOW) != 0) {
            return std::unexpected(errno);
        }
        const auto node = listedNodeAt(folder, name);
        const bool isSame = node && node->id.inode == found.info.st_ino
            && makedev(node->id.deviceMajor, node->id.deviceMinor) == found.info.st_dev
            && (node->mode & S_IFMT) == (found.info.st_mode & S_IFMT);
        // Each save and each new right changes the time, so another time alone does not mean
        // another file. When the id was the same before the data came, it is one file.
        if (isSame && (node->changed == nanoseconds(found.info.st_ctim) || node->id == last)) {
            found.id = node->id;
        }
        if (look == kMaxLooks || found.id != NodeId{}) {
            return found;
        }
        last = node ? node->id : NodeId{};
    }
}

void readDesktopFile(int folder, const QString& path, ScanRecord& record, const QList<QByteArray>& languages)
{
    FileEntry& entry = record.entry;
    const auto opened = openToRead(folder, entry.fileName);
    const auto content =
        opened ? readContent(*opened, kMaxDesktopFileBytes, Limit::Refuse) : std::unexpected(opened.error());
    if (!content) {
        return; // it stays a plain file
    }
    auto file = parseDesktopFile(*content, languages);
    if (!file) {
        return;
    }
    entry.kind = file->type == DesktopFile::Type::Link ? EntryKind::LocationLink : EntryKind::AppLink;
    entry.appName = std::move(file->name);
    entry.icon = std::move(file->icon);
    entry.url = std::move(file->url);
    if (const auto app = parseAppFile(*content, languages)) {
        record.appKey = keyOf(*app);
        record.approvalKey = approvalKey(*content, *app, locationOf(pathOfEntry(path, entry.fileName)));
    }
}

/// Sets each field that comes from the content of a regular file.
void readEntry(const QMimeDatabase& types, int folder, const QString& path, ScanRecord& record,
               const QList<QByteArray>& languages)
{
    FileEntry& entry = record.entry;
    entry.mimeType = typeOfRegularFile(types, folder, entry.fileName);
    if (entry.fileName.endsWith(".desktop")) {
        readDesktopFile(folder, path, record, languages);
    } else if (entry.mimeType.startsWith(QLatin1String("image/"))) {
        entry.kind = EntryKind::Picture;
    } else if (isArchiveType(entry.mimeType)) {
        entry.kind = EntryKind::Archive;
    }
}

void takeEntry(ScanRecord& record, const ScanRecord& last)
{
    record.approvalKey = last.approvalKey;
    record.appKey = last.appKey;
    FileEntry& entry = record.entry;
    const FileEntry& previous = last.entry;
    entry.kind = previous.kind;
    entry.mimeType = previous.mimeType;
    entry.appName = previous.appName;
    entry.icon = previous.icon;
    entry.url = previous.url;
}

/// True when the user allowed this app link, or when the entry is a link to an
/// app of the system.
bool mayLaunch(int folder, const ScanRecord& record, const QByteArrayList& approvals, SystemApps& systemApps)
{
    if (record.entry.kind != EntryKind::AppLink) {
        return false;
    }
    if (approvals.contains(record.approvalKey)) {
        return true;
    }
    if (!record.entry.isSymlink) {
        return false;
    }
    const auto file = openToRead(folder, record.entry.fileName);
    return file && systemApps.has(*file);
}

QString readLink(int folder, const QByteArray& name)
{
    QByteArray text(PATH_MAX, Qt::Uninitialized);
    const ssize_t length = ::readlinkat(folder, name.constData(), text.data(), size_t(text.size()));
    if (length < 0) {
        return {};
    }
    text.truncate(length);
    return decodeUtf8(text);
}

FolderProblem unreadable(const QString& folder, int error)
{
    return {FolderState::Unreadable,
            QStringLiteral("The desktop folder %1 cannot be read: %2").arg(folder, errorText(error))};
}

} // namespace

NodeStamp stampOf(const struct stat& info)
{
    return {quint64(info.st_dev), quint64(info.st_ino), qint64(info.st_size), nanoseconds(info.st_mtim),
            nanoseconds(info.st_ctim)};
}

qint64 settledTime()
{
    timespec clock{};
    ::clock_gettime(CLOCK_REALTIME, &clock);
    return nanoseconds(clock) - kSettleNanoseconds;
}

NodeStamp stampOfPath(const QString& path)
{
    struct stat info{};
    return ::stat(QFile::encodeName(path).constData(), &info) == 0 ? stampOf(info) : NodeStamp{};
}

NodeStamp stampOfDescriptor(const Descriptor& descriptor)
{
    struct stat info{};
    return ::fstat(descriptor.get(), &info) == 0 ? stampOf(info) : NodeStamp{};
}

std::expected<Descriptor, FolderProblem> openFolder(const QString& folder, const QString& home)
{
    if (!QDir::isAbsolutePath(folder)) {
        return std::unexpected(
            FolderProblem{FolderState::Missing,
                          QStringLiteral("The path of the desktop folder is not absolute: \"%1\"").arg(folder)});
    }
    struct stat homeInfo{};
    const bool hasHome = ::stat(QFile::encodeName(home).constData(), &homeInfo) == 0;
    const auto homeProblem = [&folder] {
        return std::unexpected(FolderProblem{FolderState::HomeFolder,
                                             QStringLiteral("The desktop folder %1 is the home folder").arg(folder)});
    };

    const QByteArray path = QFile::encodeName(folder);
    struct stat info{};
    if (::stat(path.constData(), &info) != 0) {
        const int error = errno;
        if (error == ENOENT || error == ENOTDIR || error == ELOOP) {
            return std::unexpected(
                FolderProblem{FolderState::Missing,
                              QStringLiteral("The desktop folder %1 is missing: %2").arg(folder, errorText(error))});
        }
        return std::unexpected(unreadable(folder, error));
    }
    // Before open(), so that a home folder that cannot be read gives the same
    // state.
    if (hasHome && isSameNode(info, homeInfo)) {
        return homeProblem();
    }
    if (!S_ISDIR(info.st_mode)) {
        return std::unexpected(FolderProblem{FolderState::NotAFolder,
                                             QStringLiteral("The desktop folder %1 is not a folder").arg(folder)});
    }
    Descriptor descriptor(::open(path.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!descriptor.isValid() || ::fstat(descriptor.get(), &info) != 0) {
        return std::unexpected(unreadable(folder, errno));
    }
    // Again, because the path can name another folder now.
    if (hasHome && isSameNode(info, homeInfo)) {
        return homeProblem();
    }
    return descriptor;
}

std::expected<std::vector<ScanRecord>, FolderProblem>
scanFolder(const Descriptor& descriptor, const QString& folder, const std::vector<ScanRecord>& previous,
           const QList<QByteArray>& languages, const QByteArrayList& approvals, SystemApps& systemApps,
           const std::atomic<bool>& cancel)
{
    const Listing listing = openListing(descriptor.get());
    if (!listing) {
        return std::unexpected(unreadable(folder, errno));
    }

    QHash<QByteArray, const ScanRecord*> known;
    known.reserve(qsizetype(previous.size()));
    for (const ScanRecord& record : previous) {
        known.insert(record.entry.fileName, &record);
    }
    const qint64 settledBefore = settledTime();
    const QString prefix = folder.endsWith(u'/') ? folder : folder + u'/';
    const QMimeDatabase types;

    std::vector<ScanRecord> records;
    records.reserve(previous.size());
    while (!cancel.load(std::memory_order_relaxed)) {
        const char* const name = nextName(listing);
        if (!name) {
            if (errno != 0) {
                return std::unexpected(unreadable(folder, errno));
            }
            break;
        }

        const auto found = lookAt(descriptor.get(), name);
        const bool isBroken = !found;
        if (isBroken) {
            if (found.error() == ENOENT) {
                continue; // it went away after the listing
            }
            if (found.error() == EACCES && ::faccessat(descriptor.get(), ".", X_OK, AT_EACCESS) != 0) {
                return std::unexpected(unreadable(folder, EACCES)); // no right to search the folder
            }
            // One entry is broken, such as the mount point of a dead server or
            // a mount of another user. It stays visible, with no data.
        }

        ScanRecord record;
        FileEntry& entry = record.entry;
        entry.fileName = QByteArray(name);
        entry.name = decodeUtf8(entry.fileName);
        entry.nameIsUtf8 = entry.name.toUtf8() == entry.fileName;
        if (entry.nameIsUtf8) {
            entry.path = prefix + entry.name;
        }
        entry.isHidden = entry.fileName.startsWith('.') || entry.fileName.endsWith('~');
        if (isBroken) {
            entry.label = displayText(entry.name);
            entry.mimeType = QStringLiteral("application/octet-stream");
            records.push_back(std::move(record));
            continue;
        }
        const struct stat& node = found->info;
        entry.id = found->id;

        struct stat target = node;
        entry.isSymlink = S_ISLNK(node.st_mode);
        if (entry.isSymlink) {
            entry.linkTarget = readLink(descriptor.get(), entry.fileName);
            entry.isDangling = ::fstatat(descriptor.get(), name, &target, 0) != 0;
            if (entry.isDangling) {
                target = node;
            }
        }
        entry.modified = nanoseconds(target.st_mtim);
        // A new name of a link changes only the link.
        entry.changed = std::max(nanoseconds(node.st_ctim), nanoseconds(target.st_ctim));
        entry.size = S_ISDIR(target.st_mode) ? 0 : qint64(target.st_size);
        record.node = stampOf(node);
        record.target = stampOf(target);
        record.settled = record.node.changed < settledBefore && record.target.changed < settledBefore;

        if (entry.isDangling) {
            entry.mimeType = QStringLiteral("inode/symlink");
        } else if (S_ISREG(target.st_mode)) {
            const ScanRecord* const last = known.value(entry.fileName);
            if (last && last->settled && last->node == record.node && last->target == record.target) {
                takeEntry(record, *last);
            } else {
                readEntry(types, descriptor.get(), folder, record, languages);
            }
        } else {
            entry.mimeType = typeOfSpecialFile(target.st_mode);
            entry.kind = S_ISDIR(target.st_mode) ? EntryKind::Folder : EntryKind::File;
        }
        entry.mayLaunch = mayLaunch(descriptor.get(), record, approvals, systemApps);
        const bool showsAppName =
            hasVisibleText(entry.appName) && (entry.kind == EntryKind::LocationLink || entry.mayLaunch);
        entry.label = displayText(showsAppName ? entry.appName : entry.name);
        records.push_back(std::move(record));
    }
    return records;
}

} // namespace PhosphorServiceFiles
