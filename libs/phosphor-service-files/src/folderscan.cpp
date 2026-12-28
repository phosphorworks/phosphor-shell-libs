// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "folderscan.h"

#include "approvalkey.h"
#include "desktopfile.h"
#include "filecontent.h"
#include "nametext.h"

#include <PhosphorServiceFiles/FileName.h>

#include <QDir>
#include <QFile>
#include <QHash>
#include <QMimeDatabase>

#include <cerrno>
#include <limits>

#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

/// What the MIME database gets of a file whose name does not tell the type.
constexpr qint64 kMimeBytes = 4096;

constexpr qint64 kNanosecondsPerSecond = 1'000'000'000;

/// A file that changed less than this before the scan can change again with
/// the same time.
constexpr qint64 kSettleNanoseconds = kNanosecondsPerSecond;

/// A file system can hold a time that nanoseconds in 64 bits cannot.
qint64 nanoseconds(const timespec& time)
{
    constexpr qint64 limit = std::numeric_limits<qint64>::max() / kNanosecondsPerSecond - 1;
    return qBound(-limit, qint64(time.tv_sec), limit) * kNanosecondsPerSecond + qint64(time.tv_nsec);
}

NodeStamp stampOf(const struct stat& info)
{
    return {quint64(info.st_dev), quint64(info.st_ino), qint64(info.st_size), nanoseconds(info.st_mtim),
            nanoseconds(info.st_ctim)};
}

bool isSameNode(const struct stat& a, const struct stat& b)
{
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

QString typeOfSpecialFile(mode_t mode)
{
    if (S_ISDIR(mode)) {
        return QStringLiteral("inode/directory");
    }
    if (S_ISFIFO(mode)) {
        return QStringLiteral("inode/fifo");
    }
    if (S_ISSOCK(mode)) {
        return QStringLiteral("inode/socket");
    }
    if (S_ISCHR(mode)) {
        return QStringLiteral("inode/chardevice");
    }
    return QStringLiteral("inode/blockdevice");
}

/// The name decides when it is clear. Only another file is opened.
QString typeOfRegularFile(const QMimeDatabase& types, int folder, const FileEntry& entry)
{
    const QList<QMimeType> byName = types.mimeTypesForFileName(entry.name);
    if (byName.size() == 1) {
        return byName.constFirst().name();
    }
    const auto file = openToRead(folder, entry.fileName);
    if (const auto head = file ? readContent(*file, kMimeBytes, Limit::Truncate) : std::unexpected(file.error())) {
        return types.mimeTypeForFileNameAndData(entry.name, *head).name();
    }
    return byName.isEmpty() ? QStringLiteral("application/octet-stream") : byName.constFirst().name();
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
        record.approvalKey = approvalKey(*content, *app, locationOf(pathOfEntry(path, entry.fileName)));
    }
}

/// Sets each field that comes from the content of a regular file.
void readEntry(const QMimeDatabase& types, int folder, const QString& path, ScanRecord& record,
               const QList<QByteArray>& languages)
{
    FileEntry& entry = record.entry;
    entry.mimeType = typeOfRegularFile(types, folder, entry);
    if (entry.fileName.endsWith(".desktop")) {
        readDesktopFile(folder, path, record, languages);
    } else if (entry.mimeType.startsWith(QLatin1String("image/"))) {
        entry.kind = EntryKind::Picture;
    }
}

void takeEntry(ScanRecord& record, const ScanRecord& last)
{
    record.approvalKey = last.approvalKey;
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
    timespec clock{};
    ::clock_gettime(CLOCK_REALTIME, &clock);
    const qint64 settledBefore = nanoseconds(clock) - kSettleNanoseconds;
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

        struct stat node{};
        bool isBroken = false;
        if (::fstatat(descriptor.get(), name, &node, AT_SYMLINK_NOFOLLOW) != 0) {
            if (errno == ENOENT) {
                continue; // it went away after the listing
            }
            if (errno == EACCES && ::faccessat(descriptor.get(), ".", X_OK, AT_EACCESS) != 0) {
                return std::unexpected(unreadable(folder, EACCES)); // no right to search the folder
            }
            // One entry is broken, such as the mount point of a dead server or
            // a mount of another user. It stays visible, with no data.
            isBroken = true;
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
        entry.device = quint64(node.st_dev);
        entry.inode = quint64(node.st_ino);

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
            !entry.appName.isEmpty() && (entry.kind == EntryKind::LocationLink || entry.mayLaunch);
        entry.label = displayText(showsAppName ? entry.appName : entry.name);
        records.push_back(std::move(record));
    }
    return records;
}

} // namespace PhosphorServiceFiles
