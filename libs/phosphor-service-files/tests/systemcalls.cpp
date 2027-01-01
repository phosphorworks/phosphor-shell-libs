// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "systemcalls.h"

#include <QHash>

#include <atomic>
#include <cerrno>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <new>
#include <utility>

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

bool s_playsRoot = false;
std::optional<uid_t> s_user;
std::optional<uid_t> s_fileOwner;
QHash<QByteArray, SystemCalls::Rights> s_rights;
int s_writeError = 0;
int s_syncError = 0;
std::function<void()> s_beforeStart;
int s_openError = 0;
QByteArray s_closedName;
QByteArray s_openName;
std::function<void()> s_afterOpen;
char s_programFolder[4096] = "/no-program-folder";

/// What the library asks for in its check of the owner. Qt asks for more.
constexpr unsigned int kOwnerMask = STATX_TYPE | STATX_MODE | STATX_UID | STATX_INO;

bool isMainThread()
{
    return ::gettid() == ::getpid();
}

template<typename Function>
Function* real(const char* name)
{
    return reinterpret_cast<Function*>(::dlsym(RTLD_NEXT, name));
}

QByteArray keyOf(const struct statx& info)
{
    return QByteArray::number(info.stx_dev_major) + ':' + QByteArray::number(info.stx_dev_minor) + ':'
        + QByteArray::number(quint64(info.stx_ino));
}

int realStatx(int folder, const char* name, int flags, unsigned int mask, struct statx* info)
{
    static auto* const call = real<int(int, const char*, int, unsigned int, struct statx*)>("statx");
    return call(folder, name, flags, mask, info);
}

void runOnce(std::function<void()>& act)
{
    if (const auto run = std::exchange(act, {})) {
        run();
    }
}

/// The children count too, so it is in a memory that they share.
std::atomic<int>& starts()
{
    static_assert(std::atomic<int>::is_always_lock_free);
    static auto* const count = [] {
        void* const memory =
            ::mmap(nullptr, sizeof(std::atomic<int>), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        if (memory == MAP_FAILED) {
            std::abort();
        }
        return new (memory) std::atomic<int>(0);
    }();
    return *count;
}

/// Runs in the child between the fork and the start, so it only reads.
bool isTestProgram(const char* path)
{
    const std::size_t length = std::strlen(s_programFolder);
    return std::strncmp(path, s_programFolder, length) == 0 && path[length] == '/' && !std::strstr(path, "/../");
}

} // namespace

void SystemCalls::reset()
{
    s_playsRoot = false;
    s_user.reset();
    s_fileOwner.reset();
    s_rights.clear();
    s_writeError = 0;
    s_syncError = 0;
    s_openError = 0;
    s_beforeStart = {};
    s_afterOpen = {};
    starts() = 0; // it also makes the memory, before a child needs it
}

int SystemCalls::startCount()
{
    return starts();
}

void SystemCalls::playRoot()
{
    s_playsRoot = true;
}

void SystemCalls::setRights(const QByteArray& path, const Rights& rights)
{
    struct statx info{};
    if (realStatx(AT_FDCWD, path.constData(), 0, kOwnerMask, &info) != 0) {
        std::abort();
    }
    s_rights.insert(keyOf(info), rights);
}

void SystemCalls::setUser(uid_t user)
{
    s_user = user;
}

void SystemCalls::setFileOwner(uid_t owner)
{
    s_fileOwner = owner;
}

void SystemCalls::setWriteError(int error)
{
    s_writeError = error;
}

void SystemCalls::setSyncError(int error)
{
    s_syncError = error;
}

void SystemCalls::setOpenError(const QByteArray& name, int error)
{
    s_closedName = name;
    s_openError = error;
}

void SystemCalls::setBeforeStart(std::function<void()> act)
{
    s_beforeStart = std::move(act);
}

void SystemCalls::setAfterOpen(const QByteArray& name, std::function<void()> act)
{
    s_openName = name;
    s_afterOpen = std::move(act);
}

void SystemCalls::setProgramFolder(const QByteArray& folder)
{
    qstrncpy(s_programFolder, folder.constData(), sizeof s_programFolder);
}

#define FAKE extern "C" __attribute__((visibility("default")))

FAKE int statx(int folder, const char* __restrict name, int flags, unsigned int mask,
               struct statx* __restrict info) noexcept
{
    const int result = realStatx(folder, name, flags, mask, info);
    if (result != 0 || !s_playsRoot || mask != kOwnerMask) {
        return result;
    }
    const SystemCalls::Rights rights = s_rights.value(keyOf(*info));
    if (rights.isUnknown) {
        errno = EIO;
        return -1;
    }
    info->stx_uid = rights.owner;
    info->stx_mode = __u16((info->stx_mode & S_IFMT) | 0755 | rights.extraMode);
    return 0;
}

FAKE int faccessat(int folder, const char* name, int mode, int flags) noexcept
{
    static auto* const call = real<int(int, const char*, int, int)>("faccessat");
    if (mode == X_OK && !isMainThread()) {
        runOnce(s_beforeStart);
    }
    if (!s_playsRoot || mode != W_OK || (flags & AT_EMPTY_PATH) == 0) {
        return call(folder, name, mode, flags);
    }
    struct statx info{};
    if (realStatx(folder, name, AT_EMPTY_PATH, kOwnerMask, &info) != 0) {
        return -1;
    }
    errno = s_rights.value(keyOf(info)).writeError;
    return errno == 0 ? 0 : -1;
}

FAKE int fstat(int file, struct stat* info) noexcept
{
    static auto* const call = real<int(int, struct stat*)>("fstat");
    const int result = call(file, info);
    if (result == 0 && s_fileOwner) {
        info->st_uid = *s_fileOwner;
    } else if (result == 0 && s_user && info->st_uid == ::getuid()) {
        info->st_uid = *s_user;
    }
    return result;
}

FAKE uid_t geteuid() noexcept
{
    static auto* const call = real<uid_t()>("geteuid");
    return s_user.value_or(call());
}

FAKE int openat(int folder, const char* name, int flags, ...)
{
    static auto* const call = real<int(int, const char*, int, mode_t)>("openat");
    mode_t mode = 0;
    if ((flags & O_CREAT) != 0) {
        va_list arguments;
        va_start(arguments, flags);
        mode = va_arg(arguments, mode_t);
        va_end(arguments);
    }
    if (s_openError != 0 && !isMainThread() && s_closedName == name) {
        errno = s_openError;
        return -1;
    }
    const int file = call(folder, name, flags, mode);
    if (s_afterOpen && !isMainThread() && s_openName == name) {
        const int error = errno;
        runOnce(s_afterOpen);
        errno = error;
    }
    return file;
}

/// What openat() is with _FORTIFY_SOURCE, when the compiler does not know the flags. The mode keeps the header from
/// making a call of this function again.
FAKE int __openat_2(int folder, const char* name, int flags)
{
    return openat(folder, name, flags, mode_t(0));
}

FAKE ssize_t write(int file, const void* data, size_t size)
{
    static auto* const call = real<ssize_t(int, const void*, size_t)>("write");
    struct stat info{};
    // The threads of Qt wake each other with a write into an event file.
    if (s_writeError != 0 && !isMainThread() && ::fstat(file, &info) == 0 && S_ISREG(info.st_mode)) {
        errno = s_writeError;
        return -1;
    }
    return call(file, data, size);
}

FAKE int fsync(int file)
{
    static auto* const call = real<int(int)>("fsync");
    if (s_syncError != 0 && !isMainThread()) {
        errno = s_syncError;
        return -1;
    }
    return call(file);
}

FAKE int execve(const char* path, char* const arguments[], char* const environment[]) noexcept
{
    static auto* const call = real<int(const char*, char* const[], char* const[])>("execve");
    if (!isTestProgram(path)) {
        errno = EPERM;
        return -1;
    }
    ++starts();
    const int result = call(path, arguments, environment);
    --starts(); // it comes back only when the start fails
    return result;
}

FAKE int execv(const char* path, char* const arguments[]) noexcept
{
    static auto* const call = real<int(const char*, char* const[])>("execv");
    if (!isTestProgram(path)) {
        errno = EPERM;
        return -1;
    }
    ++starts();
    const int result = call(path, arguments);
    --starts(); // it comes back only when the start fails
    return result;
}
