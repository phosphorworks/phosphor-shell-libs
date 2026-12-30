// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "mimeappsfile.h"

#include "entrymove.h"
#include "filecontent.h"
#include "nametext.h"
#include "trashgate.h"

#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QRandomGenerator>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <memory>
#include <optional>
#include <utility>

#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

constexpr qint64 kMaxListBytes = 1024 * 1024;
constexpr int kLockWaitMs = 2000;
/// How often a save starts again after a write of another program.
constexpr int kMaxTries = 10;
constexpr QByteArrayView kFileName = "mimeapps.list";

std::expected<QByteArray, int> readFile(int folder, const QByteArray& name)
{
    const auto file = openToRead(folder, name);
    return file ? readContent(*file, kMaxListBytes, Limit::Refuse) : std::unexpected(file.error());
}

MimeAppsList readList(const QByteArray& path, QStringList& faults)
{
    const auto content = readFile(AT_FDCWD, path);
    if (content) {
        return parseMimeApps(*content);
    }
    if (content.error() != ENOENT && content.error() != ENOTDIR) {
        faults.append(QStringLiteral("Cannot read %1: %2").arg(quotedName(path), errorText(content.error())));
    }
    return {};
}

std::unexpected<SaveProblem> systemProblem(const QByteArray& path, int error, bool isUnchanged = true)
{
    const QString text = isUnchanged ? QStringLiteral("Cannot change %1, and nothing changed: %2")
                                     : QStringLiteral("Cannot tell if %1 changed: %2");
    return std::unexpected(SaveProblem{.kind = SaveProblem::Kind::System,
                                       .error = error,
                                       .reason = text.arg(quotedName(path), errorText(error))});
}

std::unexpected<SaveProblem> busyProblem(const QByteArray& path)
{
    return std::unexpected(SaveProblem{
        .kind = SaveProblem::Kind::Busy,
        .reason = QStringLiteral("Another program writes %1 now, and nothing changed").arg(quotedName(path))});
}

/// The place of the file after each link.
struct Target
{
    QByteArray path;
    QByteArray name;
    Descriptor folder;
};

std::expected<Target, int> findTarget(const QByteArray& path)
{
    Target target;
    struct stat info{};
    if (::lstat(path.constData(), &info) == 0 && S_ISLNK(info.st_mode)) {
        // A link with no target gives ENOENT here. No file is made for it,
        // because its place can be a disk that is not there now.
        const std::unique_ptr<char, decltype(&::free)> real(::realpath(path.constData(), nullptr), &::free);
        if (!real) {
            return std::unexpected(errno);
        }
        target.path = real.get();
    } else {
        target.path = path;
    }
    const qsizetype slash = target.path.lastIndexOf('/');
    target.name = target.path.sliced(slash + 1);
    TrashGate::check(target.path);
    target.folder = Descriptor(::open(target.path.first(slash + 1).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!target.folder.isValid()) {
        return std::unexpected(errno);
    }
    TrashGate::check(target.folder);
    return target;
}

/// The content of the file and its rights. A missing file has none.
struct Present
{
    QByteArray content;
    mode_t mode = 0600;
    gid_t group = 0;
    /// The rights of the group are only the limit of an access list.
    bool hasAccessList = false;
    bool isThere = false;
};

std::expected<Present, int> readPresent(const Target& target)
{
    const auto file = openToRead(target.folder.get(), target.name);
    if (!file) {
        return file.error() == ENOENT ? std::expected<Present, int>(Present{}) : std::unexpected(file.error());
    }
    struct stat info{};
    if (::fstat(file->get(), &info) != 0) {
        return std::unexpected(errno);
    }
    // A new file in its place would take the file away from its owner, or
    // ignore that the user protected it.
    if (info.st_uid != ::geteuid()
        || ::faccessat(target.folder.get(), target.name.constData(), W_OK, AT_EACCESS) != 0) {
        return std::unexpected(EACCES);
    }
    auto content = readContent(*file, kMaxListBytes, Limit::Refuse);
    if (!content) {
        return std::unexpected(content.error());
    }
    return Present{.content = std::move(*content),
                   .mode = mode_t(info.st_mode & 07777),
                   .group = info.st_gid,
                   .hasAccessList = ::fgetxattr(file->get(), "system.posix_acl_access", nullptr, 0) > 0,
                   .isThere = true};
}

/// The hidden file beside the target. It goes away with this object, but only when
/// it is still the one that the object owns.
class NewFile
{
public:
    explicit NewFile(const Target& target)
        : m_folder(target.folder.get())
        , m_name('.' + target.name + ".phosphor-" + QByteArray::number(QRandomGenerator::system()->generate64(), 36))
    {
    }
    Q_DISABLE_COPY_MOVE(NewFile)
    ~NewFile()
    {
        static_cast<void>(discard());
    }

    /// Gives the file the rights of `like`. When it cannot have the group of
    /// it, the rights of the group would go to another one, so they go away.
    [[nodiscard]] int write(const QByteArray& content, const Present& like)
    {
        Descriptor file(
            ::openat(m_folder, m_name.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
        if (!file.isValid()) {
            return errno;
        }
        // The disk keeps the number of an open file. `file` closes at the end of the
        // write, because some disks write the content only then.
        m_own = Descriptor(::fcntl(file.get(), F_DUPFD_CLOEXEC, 0));
        if (!m_own.isValid()) {
            const int error = errno;
            m_own = std::move(file);
            return error;
        }
        if (const int error = writeAll(file, content); error != 0) {
            return error;
        }
        mode_t mode = like.mode;
        if (like.isThere && (like.hasAccessList || ::fchown(file.get(), uid_t(-1), like.group) != 0)) {
            mode &= ~mode_t(S_IRWXG | S_ISGID);
        }
        return ::fchmod(file.get(), mode) == 0 ? 0 : errno;
    }

    [[nodiscard]] const QByteArray& name() const
    {
        return m_name;
    }
    /// The own file. It has the hidden name until a rename.
    [[nodiscard]] const Descriptor& file() const
    {
        return m_own;
    }
    /// The file at the hidden name is this open one now.
    void own(Descriptor file)
    {
        m_own = std::move(file);
    }
    /// The file at the hidden name stays, or it has another name now.
    void release()
    {
        m_own = Descriptor();
    }
    /// The file at the hidden name stays, and the caller gets the one from here.
    [[nodiscard]] Descriptor take()
    {
        return std::exchange(m_own, Descriptor());
    }
    /// Removes the file now. False when a file can still have the name.
    [[nodiscard]] bool discard()
    {
        const Descriptor file = take();
        return !file.isValid() || removeOwnFile(m_folder, m_name, file.get());
    }

private:
    int m_folder;
    QByteArray m_name;
    Descriptor m_own;
};

/// Removes the hidden file too, and tells when a file stays there.
std::unexpected<SaveProblem> systemProblem(const QByteArray& path, int error, NewFile& hidden, bool isUnchanged = true)
{
    auto problem = systemProblem(path, error, isUnchanged);
    if (!hidden.discard()) {
        problem.error().reason += QStringLiteral(". A file with the name %1 stays").arg(quotedName(hidden.name()));
    }
    return problem;
}

/// The newest file of another program could not come back to its name.
std::unexpected<SaveProblem> hiddenProblem(const Target& target, const NewFile& hidden, int error, bool isSure = true)
{
    const QString text = isSure
        ? QStringLiteral("Another program wrote %1 at the same moment. Its file is now %2: %3")
        : QStringLiteral("Another program wrote %1 at the same moment. Its file can be %2 now: %3");
    return std::unexpected(
        SaveProblem{.kind = SaveProblem::Kind::System,
                    .error = error,
                    .reason = text.arg(quotedName(target.path), quotedName(hidden.name()), errorText(error))});
}

/// The list has a file of another program, and nobody can tell if the hidden file is
/// a newer one.
std::unexpected<SaveProblem> unsureProblem(const Target& target, const NewFile& hidden, int error)
{
    return std::unexpected(SaveProblem{
        .kind = SaveProblem::Kind::System,
        .error = error,
        .reason =
            QStringLiteral("Another program wrote %1 at the same moment. %2 stays, because it can be a newer file: %3")
                .arg(quotedName(target.path), quotedName(hidden.name()), errorText(error))});
}

/// An open file and its content.
struct Look
{
    Descriptor file;
    QByteArray content;
};

std::expected<Look, int> lookAt(int folder, const QByteArray& name)
{
    auto file = openToRead(folder, name);
    if (!file) {
        return std::unexpected(file.error());
    }
    auto content = readContent(*file, kMaxListBytes, Limit::Refuse);
    if (!content) {
        return std::unexpected(content.error());
    }
    return Look{std::move(*file), std::move(*content)};
}

bool isSameFile(const Descriptor& one, const Descriptor& other)
{
    const auto a = nodeOf(one.get());
    const auto b = nodeOf(other.get());
    return a && b && a->id == b->id;
}

int renameIn(int folder, const QByteArray& from, const QByteArray& to, unsigned int flags)
{
    return ::renameat2(folder, from.constData(), folder, to.constData(), flags) == 0 ? 0 : errno;
}

/// As `renameIn()`, for the open file at `from`. A disk can do it and report an error, such as
/// when it loses the answer of its server. So the names tell it then.
int renameOwn(int folder, const QByteArray& from, const QByteArray& to, unsigned int flags, const Descriptor& file)
{
    const int error = renameIn(folder, from, to, flags);
    const auto own = error != 0 ? nodeOf(file.get()) : std::unexpected(0);
    return own && isMoved(folder, from, folder, to, own->id) ? 0 : error;
}

/// The name still has this open file.
bool hasFile(int folder, const QByteArray& name, const Descriptor& file)
{
    const auto own = nodeOf(file.get());
    const auto now = freshNodeAt(folder, name);
    return own && now && now->id == own->id;
}

/// The rename or the hard link of the new file failed. `present` is the list from before.
std::unexpected<SaveProblem> placeProblem(const Target& target, const Present& present, int error, NewFile& next)
{
    const auto own = nodeOf(next.file().get());
    const auto there = freshNodeAt(target.folder.get(), target.name);
    // After an exchange, another program can have saved its list already.
    const bool isUnchanged = hasFile(target.folder.get(), next.name(), next.file())
        && (there ? own && there->id != own->id : there.error() == ENOENT && !present.isThere);
    if (!there && present.isThere) {
        // The hidden file can be the only list.
        next.release();
        auto problem = systemProblem(target.path, error, false);
        if (canBeThere(target.folder.get(), next.name())) {
            problem.error().reason += QStringLiteral(". A file with the name %1 stays").arg(quotedName(next.name()));
        }
        return problem;
    }
    return systemProblem(target.path, error, next, isUnchanged);
}

/// Tells why there is no lock. QLockFile does not tell the cause of each error,
/// such as a full disk. Then a file of the same size finds the cause.
std::unexpected<SaveProblem> lockProblem(const QLockFile& lock, const Target& target, const QByteArray& path)
{
    switch (lock.error()) {
    case QLockFile::LockFailedError:
        return busyProblem(path);
    case QLockFile::PermissionError:
        return systemProblem(path, EACCES);
    case QLockFile::NoError:
    case QLockFile::UnknownError:
        break;
    }
    NewFile probe(target);
    if (const int error = probe.write(QByteArray(256, '\n'), Present{}); error != 0) {
        return systemProblem(path, error, probe);
    }
    return std::unexpected(SaveProblem{
        .kind = SaveProblem::Kind::System,
        .reason = QStringLiteral("Cannot make the lock file of %1, and nothing changed").arg(quotedName(path))});
}

bool isNotSupported(int error)
{
    return error == EINVAL || error == ENOSYS || error == EOPNOTSUPP;
}

enum class Swap : quint8 {
    Done,
    /// Another program wrote the file after the read. Its content is there.
    Changed,
};

/// Puts the new file in the place of the present one, when that still has the
/// content that was read.
std::expected<Swap, SaveProblem> swapIn(const Target& target, const Present& present, const QByteArray& content)
{
    NewFile next(target);
    if (const int error = next.write(content, present); error != 0) {
        return systemProblem(target.path, error, next);
    }
    const int folder = target.folder.get();
    if (!present.isThere) {
        int error = renameOwn(folder, next.name(), target.name, RENAME_NOREPLACE, next.file());
        if (error == 0) {
            next.release();
        } else if (isNotSupported(error)) {
            error = ::linkat(folder, next.name().constData(), folder, target.name.constData(), 0) == 0 ? 0 : errno;
            error = error != 0 && hasFile(folder, target.name, next.file()) ? 0 : error;
        }
        if (error == EEXIST) {
            return Swap::Changed;
        }
        if (error != 0) {
            return placeProblem(target, present, error, next);
        }
        return Swap::Done;
    }

    const auto isPresent = [&](const QByteArray& name) {
        const auto now = readFile(folder, name);
        return now && *now == present.content;
    };
    if (!isPresent(target.name)) {
        return Swap::Changed;
    }
    const int error = renameOwn(folder, next.name(), target.name, RENAME_EXCHANGE, next.file());
    // With no sure look, the hidden name can have the old list, and that must not come back.
    if (error != 0 && !hasFile(folder, next.name(), next.file())) {
        return placeProblem(target, present, error, next);
    }
    if (error == ENOENT) {
        return Swap::Changed;
    }
    if (isNotSupported(error)) {
        // A disk with no exchange, such as NFS. The third read is directly
        // before this rename. But when another program writes between the two,
        // its change is lost and nobody sees it. Only this file may do that:
        // with an error, such a home folder could never have a new default, and
        // what can be lost is one choice of an app, which the user can make
        // again. A file with work of the user must never take this way.
        if (!isPresent(target.name)) {
            return Swap::Changed;
        }
        const int plain = renameOwn(folder, next.name(), target.name, 0, next.file());
        if (plain != 0) {
            return placeProblem(target, present, plain, next);
        }
        next.release();
        return Swap::Done;
    }
    if (error != 0) {
        return placeProblem(target, present, error, next);
    }
    // The hidden name has the old file now. It must be the one that was read.
    auto old = lookAt(folder, next.name());
    if (old && old->content == present.content) {
        next.own(std::move(old->file));
        return Swap::Done;
    }
    Descriptor written = next.take();
    if (const int back = renameOwn(folder, target.name, next.name(), RENAME_EXCHANGE, written); back != 0) {
        // The file of the other program must not go away.
        return hiddenProblem(target, next, back, hasFile(folder, target.name, written));
    }
    // A program can have written once more between the two steps. Its file has
    // the hidden name then, and it is the newest.
    const auto left = lookAt(folder, next.name());
    if (!left && left.error() == ENOENT) {
        return Swap::Changed;
    }
    if (left && left->content == content && isSameFile(left->file, written)) {
        next.own(std::move(written));
        return Swap::Changed;
    }
    // The list is that of the other program now. Only another content is a sign of a
    // newer file. Without it, one more exchange could hide the newest list.
    if (!left || left->content == content) {
        return unsureProblem(target, next, left ? ESTALE : left.error());
    }
    if (const int again = renameOwn(folder, next.name(), target.name, RENAME_EXCHANGE, left->file); again != 0) {
        return hiddenProblem(target, next, again, hasFile(folder, next.name(), left->file));
    }
    // The hidden name should have the older file of the other program again. Any
    // other file or content there can be the newest one.
    const auto older = lookAt(folder, next.name());
    if (!old || !older || !isSameFile(older->file, old->file) || older->content != old->content) {
        return hiddenProblem(target, next, ESTALE);
    }
    next.own(std::move(old->file));
    return Swap::Changed;
}

} // namespace

MimeAppsPlaces mimeAppsPlacesFromEnvironment()
{
    MimeAppsPlaces places;
    places.userConfig = qgetenv("XDG_CONFIG_HOME");
    if (!places.userConfig.startsWith('/')) {
        places.userConfig = QFile::encodeName(QDir::homePath()) + "/.config";
    }
    QByteArray system = qgetenv("XDG_CONFIG_DIRS");
    if (system.isEmpty()) {
        system = "/etc/xdg";
    }
    const QByteArrayList folders = system.split(':');
    std::ranges::copy_if(folders, std::back_inserter(places.systemConfig), [](const QByteArray& folder) {
        return folder.startsWith('/'); // the specification ignores a relative path
    });
    const QByteArrayList desktops = qgetenv("XDG_CURRENT_DESKTOP").split(':');
    std::ranges::copy_if(desktops, std::back_inserter(places.desktops), [](const QByteArray& desktop) {
        return !desktop.isEmpty() && !desktop.contains('/'); // it becomes a part of a file name
    });
    return places;
}

QByteArrayList appFolderList(const AppFolders& folders)
{
    return QByteArrayList{folders.user} + folders.system;
}

MimeAppsFiles readMimeAppsFiles(const MimeAppsPlaces& places, const AppFolders& folders)
{
    MimeAppsFiles files;
    const auto addLevel = [&](const QByteArray& folder, qsizetype appFolder) {
        MimeAppsLevel level;
        level.appFolder = appFolder;
        for (const QByteArray& desktop : places.desktops) {
            level.desktops.append(
                readList(folder + '/' + desktop.toLower() + '-' + kFileName.toByteArray(), files.faults));
        }
        level.main = readList(folder + '/' + kFileName.toByteArray(), files.faults);
        files.levels.append(std::move(level));
    };
    addLevel(places.userConfig, -1);
    for (const QByteArray& folder : places.systemConfig) {
        addLevel(folder, -1);
    }
    const QByteArrayList apps = appFolderList(folders);
    for (qsizetype i = 0; i < apps.size(); ++i) {
        addLevel(apps[i], i);
    }
    return files;
}

std::expected<void, SaveProblem> changeUserMimeApps(const MimeAppsPlaces& places, const ChangeFile& change)
{
    const QByteArray path = places.userConfig + '/' + kFileName.toByteArray();
    TrashGate::check(path);
    if (!QDir().mkpath(QFile::decodeName(places.userConfig), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) {
        return systemProblem(path, errno != 0 ? errno : EACCES);
    }
    const auto target = findTarget(path);
    if (!target) {
        return systemProblem(path, target.error());
    }
    // Before the lock, so that a folder that nobody can write does not look
    // like a file that another program uses.
    if (::faccessat(target->folder.get(), ".", W_OK | X_OK, AT_EACCESS) != 0) {
        return systemProblem(path, errno);
    }
    QLockFile lock(QFile::decodeName(target->path) + QLatin1String(".lock"));
    if (!lock.tryLock(kLockWaitMs)) {
        return lockProblem(lock, *target, path);
    }
    for (int i = 0; i < kMaxTries; ++i) {
        const auto present = readPresent(*target);
        if (!present) {
            // An earlier try can have changed it, when the disk refused the look after that.
            return systemProblem(path, present.error(), i == 0);
        }
        if (const auto valid = checkMimeApps(present->content); !valid) {
            return std::unexpected(SaveProblem{.kind = SaveProblem::Kind::Damaged,
                                               .reason = QStringLiteral("%1 is no valid list, and nothing changed: %2")
                                                             .arg(quotedName(path), valid.error())});
        }
        const auto content = change(present->content);
        if (!content) {
            return std::unexpected(SaveProblem{.kind = SaveProblem::Kind::Refused, .reason = content.error()});
        }
        if (*content == present->content) {
            return {};
        }
        const auto swapped = swapIn(*target, *present, *content);
        if (!swapped) {
            return std::unexpected(swapped.error());
        }
        if (*swapped == Swap::Done) {
            return {};
        }
    }
    return busyProblem(path);
}

} // namespace PhosphorServiceFiles
