// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "systemapps.h"

#include <QDir>
#include <QFile>

#include <cerrno>
#include <climits>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

/// The deepest subfolder of an application folder that counts.
constexpr int kMaxDepth = 8;
/// The most entries that one search looks at.
constexpr int kMaxEntries = 100'000;

struct Facts
{
    /// The device and the inode, as bytes.
    QByteArray key;
    mode_t mode = 0;
    uid_t owner = 0;
};

std::optional<Facts> factsOf(int folder, const char* name, int flags)
{
    constexpr unsigned int wanted = STATX_TYPE | STATX_MODE | STATX_UID | STATX_INO;
    struct statx info{};
    if (::statx(folder, name, flags, wanted, &info) != 0 || (info.stx_mask & wanted) != wanted) {
        return std::nullopt;
    }
    return Facts{.key = QByteArray::number(info.stx_dev_major) + ':' + QByteArray::number(info.stx_dev_minor) + ':'
                     + QByteArray::number(quint64(info.stx_ino)),
                 .mode = info.stx_mode,
                 .owner = info.stx_uid};
}

std::optional<Facts> factsOf(const Descriptor& file)
{
    return factsOf(file.get(), "", AT_EMPTY_PATH);
}

/// True when only root can change this one file or folder.
bool onlyRootWrites(const Descriptor& file, const Facts& facts)
{
    if (facts.owner != 0) {
        return false;
    }
    // In a sticky folder, nobody can replace an entry of root. The entry gets
    // the same check.
    const bool isStickyFolder = S_ISDIR(facts.mode) && (facts.mode & S_ISVTX) != 0;
    if ((facts.mode & (S_IWGRP | S_IWOTH)) != 0 && !isStickyFolder) {
        return false;
    }
    if (::faccessat(file.get(), "", W_OK, AT_EMPTY_PATH | AT_EACCESS) == 0) {
        return false;
    }
    // EPERM is the answer for an immutable folder. Another error tells nothing
    // about the rights.
    return errno == EACCES || errno == EPERM || errno == EROFS;
}

/// True when only root can change what is at the path of the open file.
bool isPathOfRoot(const Descriptor& file)
{
    const auto wanted = factsOf(file);
    const QByteArray path = realPath(file);
    if (!wanted || path.isEmpty()) {
        return false;
    }
    Descriptor place(::open("/", O_PATH | O_DIRECTORY | O_CLOEXEC));
    auto facts = place.isValid() ? factsOf(place) : std::nullopt;
    if (!facts || !onlyRootWrites(place, *facts)) {
        return false;
    }
    const QByteArrayList parts = path.split('/');
    for (const QByteArray& part : parts) {
        if (part.isEmpty()) {
            continue;
        }
        place = Descriptor(::openat(place.get(), part.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
        facts = place.isValid() ? factsOf(place) : std::nullopt;
        if (!facts || S_ISLNK(facts->mode) || !onlyRootWrites(place, *facts)) {
            return false;
        }
    }
    return facts->key == wanted->key; // the path still leads to this file
}

Descriptor openFolderToList(int folder, const char* path, int flags = 0)
{
    return Descriptor(::openat(folder, path, O_RDONLY | O_DIRECTORY | O_CLOEXEC | flags));
}

void addEntries(const Descriptor& folder, int depth, int& left, QSet<QByteArray>& entries)
{
    const Listing listing = openListing(folder.get());
    while (const char* const name = listing && left > 0 ? nextName(listing) : nullptr) {
        --left;
        const auto node = factsOf(folder.get(), name, AT_SYMLINK_NOFOLLOW);
        if (!node) {
            continue;
        }
        if (S_ISDIR(node->mode)) {
            const Descriptor below = depth > 0 ? openFolderToList(folder.get(), name, O_NOFOLLOW) : Descriptor();
            const auto facts = below.isValid() ? factsOf(below) : std::nullopt;
            if (facts && onlyRootWrites(below, *facts)) {
                addEntries(below, depth - 1, left, entries);
            }
        } else if (QByteArrayView(name).endsWith(".desktop")) {
            const auto target = factsOf(folder.get(), name, 0);
            if (target && S_ISREG(target->mode)) {
                entries.insert(target->key);
            }
        }
    }
}

} // namespace

QByteArray realPath(const Descriptor& file)
{
    const QByteArray link = "/proc/self/fd/" + QByteArray::number(file.get());
    QByteArray path(PATH_MAX, Qt::Uninitialized);
    const ssize_t length = ::readlink(link.constData(), path.data(), size_t(path.size()));
    if (length <= 0 || length >= path.size() || path[0] != '/') {
        return {};
    }
    path.truncate(length);
    return path;
}

AppFolders appFoldersFromEnvironment()
{
    const auto applications = [](const QByteArray& folder) {
        return QByteArray(folder + "/applications");
    };
    AppFolders folders;
    QByteArray user = qgetenv("XDG_DATA_HOME");
    if (!user.startsWith('/')) {
        user = QFile::encodeName(QDir::homePath()) + "/.local/share";
    }
    folders.user = applications(user);
    QByteArray system = qgetenv("XDG_DATA_DIRS");
    if (system.isEmpty()) {
        system = "/usr/local/share:/usr/share";
    }
    const QByteArrayList parts = system.split(':');
    for (const QByteArray& part : parts) {
        if (part.startsWith('/')) { // the specification ignores a relative path
            folders.system.append(applications(part));
        }
    }
    return folders;
}

bool isInAppFolder(const Descriptor& folder, const AppFolders& folders)
{
    const QByteArray path = realPath(folder);
    if (path.isEmpty()) {
        return false;
    }
    for (const QByteArray& candidate : QByteArrayList(folders.system) << folders.user) {
        const Descriptor open(::open(candidate.constData(), O_PATH | O_DIRECTORY | O_CLOEXEC));
        const QByteArray real = open.isValid() ? realPath(open) : QByteArray();
        if (!real.isEmpty() && (path == real || path.startsWith(QByteArray(real + '/')))) {
            return true;
        }
    }
    return false;
}

SystemApps::SystemApps(AppFolders folders)
    : m_folders(std::move(folders))
{
}

bool SystemApps::has(const Descriptor& file)
{
    if (::geteuid() == 0) {
        return false; // no file is safe from this user
    }
    const auto facts = factsOf(file);
    if (!facts || !S_ISREG(facts->mode) || !isPathOfRoot(file)) {
        return false;
    }
    if (!m_entries) {
        m_entries.emplace();
        const auto user = factsOf(AT_FDCWD, m_folders.user.constData(), 0);
        int left = kMaxEntries;
        for (const QByteArray& path : std::as_const(m_folders.system)) {
            const Descriptor folder = openFolderToList(AT_FDCWD, path.constData());
            const auto found = folder.isValid() ? factsOf(folder) : std::nullopt;
            if (found && (!user || user->key != found->key) && isPathOfRoot(folder)) {
                addEntries(folder, kMaxDepth, left, *m_entries);
            }
        }
    }
    return m_entries->contains(facts->key);
}

} // namespace PhosphorServiceFiles
