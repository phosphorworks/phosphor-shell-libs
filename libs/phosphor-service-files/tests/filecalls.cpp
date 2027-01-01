// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "filecalls.h"

#include "fileids.h"

#include <QElapsedTimer>
#include <QtGlobal>

#include <atomic>
#include <cerrno>
#include <climits>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {

/// A function of the test. The threads of the library call it while the main thread can change it, because a
/// folder model reads its folder at any time. A call keeps the function that it started with.
template<typename Function>
class Shared
{
public:
    void set(Function function)
    {
        m_function = function ? std::make_shared<Function>(std::move(function)) : nullptr;
    }
    /// Null when the test has none.
    [[nodiscard]] std::shared_ptr<Function> get() const
    {
        return m_function;
    }

private:
    std::atomic<std::shared_ptr<Function>> m_function;
};

Shared<FileCalls::Hook> s_hook;
Shared<FileCalls::Stat> s_stat;
Shared<std::function<int(const QByteArray&, int)>> s_statError;
std::atomic<long> s_diskKind = 0;
QByteArray s_kindFolder;
Shared<FileCalls::Hook> s_renameFault;
QList<FileCalls::Disk> s_disks;
/// See setForgets().
struct Forgets
{
    QByteArray end;
    const std::atomic<bool>* isNow = nullptr;
    /// The files that nobody had open.
    std::set<quint64> files;
};
std::optional<Forgets> s_forgets;
QByteArray s_lockedFolder;
std::optional<uid_t> s_user;
bool s_ignoresCase = false;
bool s_hasSameInode = false;
bool s_skipsSync = false;
thread_local bool t_isInHook = false;
/// The main thread looks with the eyes of the library.
bool s_isLooking = false;

bool isFaked()
{
    return (::gettid() != ::getpid() || s_isLooking) && !t_isInHook;
}

template<typename Function>
Function* real(const char* name)
{
    return reinterpret_cast<Function*>(::dlsym(RTLD_NEXT, name));
}

/// The path of an open file.
QByteArray pathOf(int file)
{
    if (file < 0) {
        return {};
    }
    const QByteArray link = "/proc/self/fd/" + QByteArray::number(file);
    QByteArray path(PATH_MAX, Qt::Uninitialized);
    path.truncate(qMax(ssize_t(0), ::readlink(link.constData(), path.data(), size_t(path.size()))));
    return path;
}

QByteArray pathOf(int folder, const char* name)
{
    const QByteArray path = name[0] == '/' ? QByteArray() : pathOf(folder);
    return name[0] == '\0' ? path : QByteArray(path + (name[0] == '/' ? "" : "/") + name);
}

/// The disk of a path, or null.
const FileCalls::Disk* diskOf(const QByteArray& path)
{
    for (const FileCalls::Disk& disk : std::as_const(s_disks)) {
        if (path == disk.top || path.startsWith(QByteArray(disk.top + '/'))) {
            return &disk;
        }
    }
    return nullptr;
}

bool isBetweenDisks(int from, int to)
{
    return !s_disks.isEmpty() && isFaked() && diskOf(pathOf(from)) != diskOf(pathOf(to));
}

bool isLocked(int folder)
{
    return !s_lockedFolder.isEmpty() && isFaked() && pathOf(folder) == s_lockedFolder;
}

/// The error that the hook wants, or 0.
int ask(const Shared<FileCalls::Hook>& shared, const char* function, const char* from, const char* to, int folder,
        int flags = 0)
{
    if (!isFaked() || ::gettid() == ::getpid()) {
        return 0;
    }
    const std::shared_ptr<FileCalls::Hook> hook = shared.get();
    if (!hook) {
        return 0;
    }
    t_isInHook = true;
    // readdir() tells its end with an unchanged `errno`.
    const int before = errno;
    const int error = (*hook)({function, from, to, flags, pathOf(folder)});
    errno = before;
    t_isInHook = false;
    return error;
}

int ask(const char* function, const char* from, const char* to, int folder, int flags = 0)
{
    return ask(s_hook, function, from, to, folder, flags);
}

/// This process has a descriptor of a file with this inode.
bool hasOpen(quint64 inode)
{
    for (const auto& item : std::filesystem::directory_iterator("/proc/self/fd")) {
        struct stat open{};
        if (::fstat(std::stoi(item.path().filename()), &open) == 0 && open.st_ino == inode) {
            return true;
        }
    }
    return false;
}

/// True when the disk has forgotten the number of a file, now or before.
bool isForgotten(const QByteArray& path, quint64 inode)
{
    if (!s_forgets || !*s_forgets->isNow || !path.endsWith(s_forgets->end)) {
        return false;
    }
    if (!hasOpen(inode)) {
        s_forgets->files.insert(inode);
    }
    return s_forgets->files.contains(inode);
}

/// Tells what the test wants about a file.
void change(const QByteArray& path, struct statx& info)
{
    if (!isFaked()) {
        return;
    }
    if (const FileCalls::Disk* const disk = diskOf(path)) {
        info.stx_mnt_id = disk->isSubvolume ? info.stx_mnt_id : disk->mount;
        info.stx_dev_minor = uint(disk->mount);
        info.stx_mask |= STATX_MNT_ID;
    }
    if (isForgotten(path, info.stx_ino)) {
        info.stx_ino += 1U << 30U;
    }
    if (const auto stat = s_stat.get()) {
        t_isInHook = true;
        (*stat)(path, info);
        t_isInHook = false;
    }
}

/// The name of the entry that a disk with no case finds, or the name itself.
std::string found(int folder, const char* name)
{
    if (!s_ignoresCase || !isFaked()) {
        return name;
    }
    const std::string path = "/proc/self/fd/" + std::to_string(folder);
    const auto close = [](DIR* listing) {
        ::closedir(listing);
    };
    const std::unique_ptr<DIR, decltype(close)> listing(::opendir(path.c_str()), close);
    while (const dirent* const item = listing ? ::readdir(listing.get()) : nullptr) {
        if (qstricmp(item->d_name, name) == 0) {
            return item->d_name;
        }
    }
    return name;
}

bool isTaken(int folder, const char* name)
{
    if (!s_ignoresCase || !isFaked()) {
        return false; // the real call tells
    }
    return ::faccessat(folder, found(folder, name).c_str(), F_OK, AT_SYMLINK_NOFOLLOW) == 0;
}

/// A line of the status of a thread of this process. Empty when it is gone.
QByteArray threadStatus(pid_t thread, const char* key)
{
    std::ifstream file("/proc/self/task/" + std::to_string(thread) + "/status");
    const std::string start = std::string(key) + ":\t";
    for (std::string line; std::getline(file, line);) {
        if (line.starts_with(start)) {
            return QByteArray::fromStdString(line.substr(start.size()));
        }
    }
    return {};
}

/// The same as `ask()` for a call that has only a descriptor.
int askFile(const char* function, int file)
{
    if (isFaked()) {
        struct stat info{};
        if (::fstat(file, &info) == 0 && S_ISREG(info.st_mode)) {
            return ask(function, "", "", file);
        }
    }
    return 0;
}

int fail(int error)
{
    errno = error;
    return -1;
}

} // namespace

void FileCalls::setHook(Hook hook)
{
    s_hook.set(std::move(hook));
}

void FileCalls::setIgnoresCase(bool ignores)
{
    s_ignoresCase = ignores;
}

void FileCalls::setSameInode(bool isSame)
{
    s_hasSameInode = isSame;
}

void FileCalls::setSkipsSync(bool skips)
{
    s_skipsSync = skips;
}

void FileCalls::setStat(Stat change)
{
    s_stat.set(std::move(change));
    s_forgets.reset();
}

QString FileCalls::idAt(const QByteArray& path)
{
    s_isLooking = true;
    const QString id = FileIds::idAt(path);
    s_isLooking = false;
    return id;
}

QStringList FileCalls::idsIn(const QByteArray& folder, const QByteArrayList& names)
{
    QStringList ids;
    for (const QByteArray& name : names) {
        ids.append(idAt(folder + '/' + name));
    }
    return ids;
}

void FileCalls::setDiskKind(long kind, const QByteArray& folder)
{
    s_kindFolder = folder;
    s_diskKind = kind;
}

void FileCalls::setStatError(std::function<int(const QByteArray& path, int flags)> error)
{
    s_statError.set(std::move(error));
}

void FileCalls::setRenameFault(Hook fault)
{
    s_renameFault.set(std::move(fault));
}

bool FileCalls::isOpen(const QByteArray& path)
{
    for (const auto& item : std::filesystem::directory_iterator("/proc/self/fd")) {
        std::error_code error; // the descriptor of the list itself is gone at the end
        if (std::filesystem::read_symlink(item.path(), error) == path.toStdString()) {
            return true;
        }
    }
    return false;
}

void FileCalls::setForgets(const QByteArray& end, const std::atomic<bool>& isNow)
{
    s_stat.set({});
    s_forgets = Forgets{end, &isNow, {}};
}

void FileCalls::setDisks(QList<Disk> disks)
{
    s_disks = std::move(disks);
}

void FileCalls::setLockedFolder(const QByteArray& path)
{
    s_lockedFolder = path;
}

void FileCalls::setUser(uid_t user)
{
    s_user = user;
}

void FileCalls::reset()
{
    s_lockedFolder.clear();
    s_user.reset();
    s_hook.set({});
    s_stat.set({});
    s_statError.set({});
    s_diskKind = 0;
    s_kindFolder.clear();
    s_renameFault.set({});
    s_forgets.reset();
    s_disks.clear();
    s_ignoresCase = false;
    s_hasSameInode = false;
    s_skipsSync = false;
}

bool FileCalls::isBusy()
{
    // A new thread has the name of the process until it sets its own.
    static const QByteArray process = threadStatus(::getpid(), "Name");
    std::error_code error;
    for (const auto& task : std::filesystem::directory_iterator("/proc/self/task", error)) {
        const pid_t id = std::atoi(task.path().filename().c_str());
        const QByteArray name = threadStatus(id, "Name");
        if (id != ::getpid()
            && (name == process || name == "file-actions" || name == "empty-trash" || name == "trash-state"
                || name == "file-transfer" || name == "disk-look" || name == "file-properties")) {
            return true;
        }
    }
    return false;
}

bool FileCalls::waitForThreads()
{
    for (int i = 0; i < 60000; ++i) {
        if (!isBusy()) {
            return true;
        }
        ::usleep(1000);
    }
    return false;
}

void FileCalls::end()
{
    if (!waitForThreads()) {
        qFatal("a thread of the library does not end");
    }
    reset();
}

void FileCalls::waitUntilMainWaits(const std::atomic<bool>& isEnding)
{
    // More than one look, because a lock can stop the main thread for a moment.
    for (int looks = 0; looks < 10;) {
        looks = isEnding && threadStatus(::getpid(), "State").startsWith('S') ? looks + 1 : 0;
        ::usleep(1000);
    }
}

bool FileCalls::waitForALaterTime(const QByteArray& folder, const QByteArray& entry)
{
    const auto isLater = [](const timespec& one, const timespec& other) {
        return one.tv_sec != other.tv_sec ? one.tv_sec > other.tv_sec : one.tv_nsec > other.tv_nsec;
    };
    struct stat last{};
    if (::stat(entry.constData(), &last) != 0) {
        qWarning("no time of %s: %s", entry.constData(), std::strerror(errno));
        return false;
    }
    const QByteArray probe = folder + "/clock-probe";
    QElapsedTimer timer;
    timer.start();
    // Some disks have steps of 2 s.
    while (!timer.hasExpired(10000)) {
        const int file = ::open(probe.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        struct stat made{};
        const bool isMade = file >= 0 && ::fstat(file, &made) == 0;
        const int error = errno;
        if (file >= 0) {
            ::close(file);
            ::unlink(probe.constData());
        }
        if (!isMade) {
            qWarning("no file for the clock in %s: %s", folder.constData(), std::strerror(error));
            return false;
        }
        // The two times of a disk can have different steps.
        if (isLater(made.st_ctim, last.st_ctim) && isLater(made.st_mtim, last.st_mtim)) {
            return true;
        }
        ::usleep(500);
    }
    qWarning("the clock of the disk of %s made no step in 10 s", entry.constData());
    return false;
}

void FileCalls::waitUntilThreadWaits(const QByteArray& name)
{
    for (int looks = 0; looks < 10;) {
        bool isWaiting = false;
        std::error_code error;
        for (const auto& task : std::filesystem::directory_iterator("/proc/self/task", error)) {
            const pid_t id = std::atoi(task.path().filename().c_str());
            isWaiting = isWaiting || (threadStatus(id, "Name") == name && threadStatus(id, "State").startsWith('S'));
        }
        looks = isWaiting ? looks + 1 : 0;
        ::usleep(1000);
    }
}

bool FileCalls::hasThread(const QByteArray& name)
{
    std::error_code error;
    for (const auto& task : std::filesystem::directory_iterator("/proc/self/task", error)) {
        if (threadStatus(std::atoi(task.path().filename().c_str()), "Name") == name) {
            return true;
        }
    }
    return false;
}

#define FAKE extern "C" __attribute__((visibility("default"))) int
#define FAKE_USER extern "C" __attribute__((visibility("default"))) uid_t

FAKE renameat2(int oldFolder, const char* from, int newFolder, const char* to, unsigned int flags) noexcept
{
    static auto* const call = real<int(int, const char*, int, const char*, unsigned int)>("renameat2");
    if (const int error = ask("renameat2", from, to, oldFolder)) {
        return fail(error);
    }
    if (isBetweenDisks(oldFolder, newFolder)) {
        const FileCalls::Disk* const fromDisk = diskOf(pathOf(oldFolder));
        const FileCalls::Disk* const toDisk = diskOf(pathOf(newFolder));
        const bool isOneMount = (!fromDisk || fromDisk->isSubvolume) && (!toDisk || toDisk->isSubvolume);
        return fail(isOneMount && ::faccessat(newFolder, to, F_OK, AT_SYMLINK_NOFOLLOW) == 0 ? EEXIST : EXDEV);
    }
    if (isLocked(oldFolder) || isLocked(newFolder)) {
        return fail(EACCES);
    }
    if ((flags & RENAME_NOREPLACE) != 0 && isTaken(newFolder, to)) {
        return fail(EEXIST);
    }
    const int result = call(oldFolder, found(oldFolder, from).c_str(), newFolder, to, flags);
    const int fault = result == 0 ? ask(s_renameFault, "renameat2", from, to, oldFolder) : 0;
    return fault != 0 ? fail(fault) : result;
}

FAKE symlinkat(const char* target, int folder, const char* to) noexcept
{
    static auto* const call = real<int(const char*, int, const char*)>("symlinkat");
    if (const int error = ask("symlinkat", "", to, folder)) {
        return fail(error);
    }
    if (isLocked(folder)) {
        return fail(EACCES);
    }
    return call(target, folder, to);
}

FAKE mkdirat(int folder, const char* to, mode_t mode) noexcept
{
    static auto* const call = real<int(int, const char*, mode_t)>("mkdirat");
    if (const int error = ask("mkdirat", "", to, folder)) {
        return fail(error);
    }
    if (isLocked(folder)) {
        return fail(EACCES);
    }
    if (isTaken(folder, to)) {
        return fail(EEXIST);
    }
    return call(folder, to, mode);
}

FAKE unlinkat(int folder, const char* from, int flags) noexcept
{
    static auto* const call = real<int(int, const char*, int)>("unlinkat");
    if (const int error = ask("unlinkat", from, "", folder)) {
        return fail(error);
    }
    if (isLocked(folder)) {
        return fail(EACCES);
    }
    return call(folder, from, flags);
}

FAKE statx(int folder, const char* __restrict from, int flags, unsigned int mask,
           struct statx* __restrict info) noexcept
{
    static auto* const call = real<int(int, const char*, int, unsigned int, struct statx*)>("statx");
    if (from[0] == '\0') {
        if (const auto statError = s_statError.get(); statError && isFaked()) {
            t_isInHook = true;
            const int error = (*statError)(pathOf(folder), flags);
            t_isInHook = false;
            if (error != 0) {
                return fail(error);
            }
        }
        const int result = call(folder, from, flags, mask, info);
        if (result == 0) {
            change(pathOf(folder), *info);
        }
        return result;
    }
    if (const int error = ask("statx", from, "", folder, flags)) {
        return fail(error);
    }
    const int result = call(folder, found(folder, from).c_str(), flags, mask, info);
    if (result == 0 && s_hasSameInode && isFaked()) {
        info->stx_ino = 1;
    }
    if (result == 0) {
        change(pathOf(folder, from), *info);
    }
    return result;
}

FAKE fstatfs(int file, struct statfs* info) noexcept
{
    static auto* const call = real<int(int, struct statfs*)>("fstatfs");
    const int result = call(file, info);
    if (const long kind = s_diskKind;
        result == 0 && kind != 0 && isFaked() && (s_kindFolder.isEmpty() || pathOf(file) == s_kindFolder)) {
        info->f_type = kind;
    }
    return result;
}

FAKE fstatfs64(int file, struct statfs64* info) noexcept
{
    static auto* const call = real<int(int, struct statfs64*)>("fstatfs64");
    const int result = call(file, info);
    if (const long kind = s_diskKind;
        result == 0 && kind != 0 && isFaked() && (s_kindFolder.isEmpty() || pathOf(file) == s_kindFolder)) {
        info->f_type = kind;
    }
    return result;
}

/// The end of a list and an error are both null. Only `errno` tells which.
extern "C" __attribute__((visibility("default"))) dirent* readdir(DIR* listing)
{
    static auto* const call = real<dirent*(DIR*)>("readdir");
    if (const int error = ask("readdir", "", "", ::dirfd(listing))) {
        errno = error;
        return nullptr;
    }
    return call(listing);
}

FAKE openat(int folder, const char* name, int flags, ...)
{
    static auto* const call = real<int(int, const char*, int, mode_t)>("openat");
    mode_t mode = 0;
    const bool makes = (flags & O_CREAT) != 0;
    if (makes || (flags & O_TMPFILE) == O_TMPFILE) {
        va_list arguments;
        va_start(arguments, flags);
        mode = va_arg(arguments, mode_t);
        va_end(arguments);
    }
    if (const int error = ask("openat", makes ? "" : name, makes ? name : "", folder, flags)) {
        return fail(error);
    }
    if ((flags & O_CREAT) != 0 && isLocked(folder)) {
        return fail(EACCES);
    }
    // The open comes too late for a file that nobody had open until now.
    struct stat before{};
    if (s_forgets && isFaked() && ::fstatat(folder, name, &before, AT_SYMLINK_NOFOLLOW) == 0) {
        isForgotten(pathOf(folder, name), before.st_ino);
    }
    return call(folder, makes ? name : found(folder, name).c_str(), flags, mode);
}

/// What openat() is with _FORTIFY_SOURCE, when the compiler does not know the flags. The mode keeps the header from
/// making a call of this function again.
FAKE __openat_2(int folder, const char* name, int flags)
{
    return openat(folder, name, flags, mode_t(0));
}

FAKE renameat(int oldFolder, const char* from, int newFolder, const char* to) noexcept
{
    static auto* const call = real<int(int, const char*, int, const char*)>("renameat");
    if (const int error = ask("renameat", from, to, oldFolder)) {
        return fail(error);
    }
    return call(oldFolder, from, newFolder, to);
}

FAKE linkat(int oldFolder, const char* from, int newFolder, const char* to, int flags) noexcept
{
    static auto* const call = real<int(int, const char*, int, const char*, int)>("linkat");
    if (const int error = ask("linkat", from, to, oldFolder)) {
        return fail(error);
    }
    if (isLocked(newFolder)) {
        return fail(EACCES);
    }
    return call(oldFolder, from, newFolder, to, flags);
}

FAKE chmod(const char* from, mode_t mode) noexcept
{
    static auto* const call = real<int(const char*, mode_t)>("chmod");
    if (const int error = ask("chmod", from, "", -1)) {
        return fail(error);
    }
    return call(from, mode);
}

/// Only the writes into a file count. Qt writes into other descriptors too.
extern "C" __attribute__((visibility("default"))) ssize_t write(int file, const void* data, size_t size)
{
    static auto* const call = real<ssize_t(int, const void*, size_t)>("write");
    // The hook is read last. Qt writes into its eventfd to pass on a result,
    // and the main thread can change the hook at that moment.
    if (isFaked()) {
        struct stat info{};
        if (::fstat(file, &info) == 0 && S_ISREG(info.st_mode)) {
            if (const int error = ask("write", "", "", file)) {
                return fail(error);
            }
        }
    }
    return call(file, data, size);
}

#define FAKE_SIZE extern "C" __attribute__((visibility("default"))) ssize_t

FAKE_SIZE pread(int file, void* data, size_t size, off_t at)
{
    static auto* const call = real<ssize_t(int, void*, size_t, off_t)>("pread");
    if (const int error = askFile("pread", file)) {
        return fail(error);
    }
    return call(file, data, size, at);
}

/// What pread() is with _FORTIFY_SOURCE.
FAKE_SIZE __pread_chk(int file, void* data, size_t size, off_t at, size_t)
{
    return pread(file, data, size, at);
}

FAKE_SIZE readlinkat(int folder, const char* __restrict name, char* __restrict text, size_t size) noexcept
{
    static auto* const call = real<ssize_t(int, const char*, char*, size_t)>("readlinkat");
    if (const int error = ask("readlinkat", name, "", folder)) {
        return fail(error);
    }
    return call(folder, name, text, size);
}

/// What readlinkat() is with _FORTIFY_SOURCE.
FAKE_SIZE __readlinkat_chk(int folder, const char* __restrict name, char* __restrict text, size_t size, size_t) noexcept
{
    return readlinkat(folder, name, text, size);
}

FAKE_SIZE pwrite(int file, const void* data, size_t size, off_t at)
{
    static auto* const call = real<ssize_t(int, const void*, size_t, off_t)>("pwrite");
    if (const int error = askFile("pwrite", file)) {
        return fail(error);
    }
    return call(file, data, size, at);
}

FAKE_SIZE copy_file_range(int source, off64_t* from, int target, off64_t* to, size_t size, unsigned int flags)
{
    static auto* const call = real<ssize_t(int, off64_t*, int, off64_t*, size_t, unsigned int)>("copy_file_range");
    if (const int error = askFile("copy_file_range", target)) {
        return fail(error);
    }
    return call(source, from, target, to, size, flags);
}

FAKE ioctl(int file, unsigned long request, ...) noexcept
{
    static auto* const call = real<int(int, unsigned long, unsigned long)>("ioctl");
    va_list arguments;
    va_start(arguments, request);
    const auto argument = va_arg(arguments, unsigned long);
    va_end(arguments);
    if (request == FICLONE) {
        if (const int error = askFile("ioctl", file)) {
            return fail(error);
        }
    }
    return call(file, request, argument);
}

/// Only a second descriptor of a file asks the hook. The thread sanitizer calls fcntl() while it
/// writes a report, and the lock of a static variable would then wait for that report. So each other
/// command goes to the system at once. The sanitizer also calls close(), and the tests need that fake.
/// So a test can still hang there. With `TSAN_OPTIONS=symbolize=0`, the sanitizer makes no such call.
/// The argument is an `unsigned long`, which is right only on a 64-bit system.
FAKE fcntl(int file, int command, ...)
{
    va_list arguments;
    va_start(arguments, command);
    const auto argument = va_arg(arguments, unsigned long);
    va_end(arguments);
    if (command != F_DUPFD_CLOEXEC) {
        return int(::syscall(SYS_fcntl, file, command, argument));
    }
    static auto* const call = real<int(int, int, unsigned long)>("fcntl");
    if (const int error = askFile("fcntl", file)) {
        return fail(error);
    }
    return call(file, command, argument);
}

FAKE fchmod(int file, mode_t mode) noexcept
{
    static auto* const call = real<int(int, mode_t)>("fchmod");
    if (const int error = ask("fchmod", "", "", file)) {
        return fail(error);
    }
    return call(file, mode);
}

FAKE faccessat(int folder, const char* name, int mode, int flags) noexcept
{
    static auto* const call = real<int(int, const char*, int, int)>("faccessat");
    if ((mode & W_OK) != 0 && qstrcmp(name, ".") == 0 && isLocked(folder)) {
        return fail(EACCES);
    }
    return call(folder, name, mode, flags);
}

FAKE_USER geteuid() noexcept
{
    static auto* const call = real<uid_t()>("geteuid");
    return s_user && isFaked() ? *s_user : call();
}

FAKE fsync(int file)
{
    static auto* const call = real<int(int)>("fsync");
    if (const int error = ask("fsync", "", "", file)) {
        return fail(error);
    }
    return s_skipsSync && isFaked() ? 0 : call(file);
}

FAKE ftruncate(int file, off_t size) noexcept
{
    static auto* const call = real<int(int, off_t)>("ftruncate");
    const int error = askFile("ftruncate", file);
    return error != 0 ? fail(error) : call(file, size);
}

FAKE sync_file_range(int file, off64_t at, off64_t size, unsigned int flags)
{
    static auto* const call = real<int(int, off64_t, off64_t, unsigned int)>("sync_file_range");
    if (const int error = askFile("sync_file_range", file)) {
        return fail(error);
    }
    return s_skipsSync && isFaked() ? 0 : call(file, at, size, flags);
}

/// It closes the file also when the hook wants an error, as the kernel does.
FAKE close(int file)
{
    static auto* const call = real<int(int)>("close");
    const int error = askFile("close", file);
    const int result = call(file);
    return error != 0 ? fail(error) : result;
}
