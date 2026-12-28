// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "folderscan.h"

#include "desktopfile.h"

#include <PhosphorServiceFiles/FileName.h>

#include <QDir>
#include <QFile>
#include <QHash>
#include <QMimeDatabase>
#include <QStringDecoder>

#include <cerrno>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>

#include <dirent.h>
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

QString errorText(int error)
{
    return QString::fromLocal8Bit(std::strerror(error));
}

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

/// A path of Qt drops a byte order mark at the start of a name, and a name
/// without its mark is the name of another file.
QString decodeUtf8(const QByteArray& bytes)
{
    QStringDecoder decoder(QStringDecoder::Utf8,
                           QStringDecoder::Flag::Stateless | QStringDecoder::Flag::ConvertInitialBom);
    return decoder.decode(bytes);
}

bool isSameNode(const struct stat& a, const struct stat& b)
{
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

enum class Limit : quint8 {
    /// A larger file gives nothing.
    Refuse,
    /// A larger file gives its first bytes.
    Truncate,
};

/// Reads a regular file of the open folder. It works with the exact bytes of
/// the name, which a path in a QString can lose. O_NONBLOCK keeps a FIFO that
/// took the place of the file from stopping the thread.
std::optional<QByteArray> readFile(int folder, const QByteArray& name, qint64 maxBytes, Limit limit)
{
    const Descriptor file(::openat(folder, name.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY));
    struct stat info{};
    if (!file.isValid() || ::fstat(file.get(), &info) != 0 || !S_ISREG(info.st_mode)) {
        return std::nullopt;
    }
    if (limit == Limit::Refuse && info.st_size > maxBytes) {
        return std::nullopt;
    }
    // One byte more shows that the file grew after fstat().
    const qint64 wanted = limit == Limit::Refuse ? maxBytes + 1 : maxBytes;
    QByteArray content(qMin(wanted, qint64(info.st_size) + 1), Qt::Uninitialized);
    qsizetype used = 0;
    while (used < wanted) {
        if (used == content.size()) {
            content.resize(qMin(wanted, qint64(used) * 2));
        }
        const ssize_t count = ::read(file.get(), content.data() + used, size_t(content.size() - used));
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            return std::nullopt;
        }
        if (count == 0) {
            break;
        }
        used += count;
    }
    if (limit == Limit::Refuse && used > maxBytes) {
        return std::nullopt;
    }
    content.truncate(used);
    return content;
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
    if (const auto head = readFile(folder, entry.fileName, kMimeBytes, Limit::Truncate)) {
        return types.mimeTypeForFileNameAndData(entry.name, *head).name();
    }
    return byName.isEmpty() ? QStringLiteral("application/octet-stream") : byName.constFirst().name();
}

void readDesktopFile(int folder, FileEntry& entry, const QList<QByteArray>& languages)
{
    const auto content = readFile(folder, entry.fileName, kMaxDesktopFileBytes, Limit::Refuse);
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
}

/// Sets each field that comes from the content of a regular file.
void readContent(const QMimeDatabase& types, int folder, FileEntry& entry, const QList<QByteArray>& languages)
{
    entry.mimeType = typeOfRegularFile(types, folder, entry);
    if (entry.fileName.endsWith(".desktop")) {
        readDesktopFile(folder, entry, languages);
    } else if (entry.mimeType.startsWith(QLatin1String("image/"))) {
        entry.kind = EntryKind::Picture;
    }
}

void takeContent(FileEntry& entry, const FileEntry& previous)
{
    entry.kind = previous.kind;
    entry.mimeType = previous.mimeType;
    entry.appName = previous.appName;
    entry.icon = previous.icon;
    entry.url = previous.url;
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

Descriptor::~Descriptor()
{
    if (m_fd >= 0) {
        ::close(m_fd);
    }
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

std::expected<std::vector<ScanRecord>, FolderProblem> scanFolder(const Descriptor& descriptor, const QString& folder,
                                                                 const std::vector<ScanRecord>& previous,
                                                                 const QList<QByteArray>& languages,
                                                                 const std::atomic<bool>& cancel)
{
    // closedir() closes the descriptor that fdopendir() gets, so it gets one of
    // its own.
    const int listing = ::openat(descriptor.get(), ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    const auto closeListing = [](DIR* directory) {
        ::closedir(directory);
    };
    const std::unique_ptr<DIR, decltype(closeListing)> directory(listing >= 0 ? ::fdopendir(listing) : nullptr,
                                                                 closeListing);
    if (!directory) {
        const int error = errno;
        if (listing >= 0) {
            ::close(listing);
        }
        return std::unexpected(unreadable(folder, error));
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
        errno = 0;
        const dirent* const item = ::readdir(directory.get());
        if (!item) {
            if (errno != 0) {
                return std::unexpected(unreadable(folder, errno));
            }
            break;
        }
        if (std::strcmp(item->d_name, ".") == 0 || std::strcmp(item->d_name, "..") == 0) {
            continue;
        }

        struct stat node{};
        bool isBroken = false;
        if (::fstatat(descriptor.get(), item->d_name, &node, AT_SYMLINK_NOFOLLOW) != 0) {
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
        entry.fileName = QByteArray(item->d_name);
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
            entry.isDangling = ::fstatat(descriptor.get(), item->d_name, &target, 0) != 0;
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
                takeContent(entry, last->entry);
            } else {
                readContent(types, descriptor.get(), entry, languages);
            }
        } else {
            entry.mimeType = typeOfSpecialFile(target.st_mode);
            entry.kind = S_ISDIR(target.st_mode) ? EntryKind::Folder : EntryKind::File;
        }
        entry.mayLaunch = entry.kind == EntryKind::AppLink && (target.st_mode & S_IXUSR) != 0;
        const bool showsAppName =
            !entry.appName.isEmpty() && (entry.kind == EntryKind::LocationLink || entry.mayLaunch);
        entry.label = displayText(showsAppName ? entry.appName : entry.name);
        records.push_back(std::move(record));
    }
    return records;
}

} // namespace PhosphorServiceFiles
