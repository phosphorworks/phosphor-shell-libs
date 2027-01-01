// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "renamecalls.h"

#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <string_view>
#include <utility>

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>

namespace {

std::function<void()> s_before;
std::function<void()> s_after;
std::string_view s_afterFunction;
std::function<void()> s_afterCall;
int s_flagError = 0;
int s_ownerError = 0;
int s_syncError = 0;
int s_syncCount = 0;
std::string_view s_faultFunction;
int s_faultError = 0;
int s_faultSkip = 0;
int s_lateError = 0;
int s_lateNumber = 0;

/// The result of a call that can change the names.
int endOfCall(int result, int error)
{
    if (result == 0 && s_lateNumber > 0 && --s_lateNumber == 0) {
        errno = s_lateError;
        return -1;
    }
    errno = error;
    return result;
}

/// The error that this call has to give, or 0.
int takeFault(std::string_view function)
{
    if (s_faultError == 0 || function != s_faultFunction || s_faultSkip-- > 0) {
        return 0;
    }
    return std::exchange(s_faultError, 0);
}

void runOnce(std::function<void()>& act)
{
    if (const auto run = std::exchange(act, {})) {
        run();
    }
}

void runAfterCall(std::string_view function)
{
    if (function == s_afterFunction) {
        const int error = errno;
        runOnce(s_afterCall);
        errno = error;
    }
}

} // namespace

void RenameCalls::setAfterCall(const char* function, std::function<void()> act)
{
    s_afterFunction = function;
    s_afterCall = std::move(act);
}

void RenameCalls::reset()
{
    s_afterFunction = {};
    s_afterCall = {};
    s_before = {};
    s_after = {};
    s_flagError = 0;
    s_ownerError = 0;
    s_syncError = 0;
    s_syncCount = 0;
    s_faultError = 0;
    s_lateNumber = 0;
}

void RenameCalls::setLateFault(int error, int number)
{
    s_lateError = error;
    s_lateNumber = number;
}

void RenameCalls::setFaultOnce(const char* function, int error, int skip)
{
    s_faultFunction = function;
    s_faultError = error;
    s_faultSkip = skip;
}

void RenameCalls::setOwnerError(int error)
{
    s_ownerError = error;
}

void RenameCalls::setSyncError(int error)
{
    s_syncError = error;
}

int RenameCalls::syncCount()
{
    return s_syncCount;
}

void RenameCalls::setBefore(std::function<void()> act)
{
    s_before = std::move(act);
}

void RenameCalls::setAfter(std::function<void()> act)
{
    s_after = std::move(act);
}

void RenameCalls::setFlagError(int error)
{
    s_flagError = error;
}

extern "C" __attribute__((visibility("default"))) int renameat2(int fromFolder, const char* from, int toFolder,
                                                                const char* to, unsigned int flags) noexcept
{
    static auto* const call =
        reinterpret_cast<int (*)(int, const char*, int, const char*, unsigned int)>(::dlsym(RTLD_NEXT, "renameat2"));
    if (flags != 0 && s_flagError != 0) {
        errno = s_flagError;
        runAfterCall("renameat2");
        return -1;
    }
    runOnce(s_before);
    const int result = call(fromFolder, from, toFolder, to, flags);
    const int error = errno;
    runOnce(s_after);
    return endOfCall(result, error);
}

extern "C" __attribute__((visibility("default"))) int fchown(int file, uid_t user, gid_t group) noexcept
{
    static auto* const call = reinterpret_cast<int (*)(int, uid_t, gid_t)>(::dlsym(RTLD_NEXT, "fchown"));
    if (s_ownerError != 0) {
        errno = s_ownerError;
        return -1;
    }
    return call(file, user, group);
}

extern "C" __attribute__((visibility("default"))) int fsync(int file)
{
    static auto* const call = reinterpret_cast<int (*)(int)>(::dlsym(RTLD_NEXT, "fsync"));
    ++s_syncCount;
    if (s_syncError != 0) {
        errno = s_syncError;
        runAfterCall("fsync");
        return -1;
    }
    return call(file);
}

extern "C" __attribute__((visibility("default"))) int linkat(int fromFolder, const char* from, int toFolder,
                                                             const char* to, int flags) noexcept
{
    static auto* const call =
        reinterpret_cast<int (*)(int, const char*, int, const char*, int)>(::dlsym(RTLD_NEXT, "linkat"));
    const int result = call(fromFolder, from, toFolder, to, flags);
    runAfterCall("linkat");
    return endOfCall(result, errno);
}

extern "C" __attribute__((visibility("default"))) int openat(int folder, const char* name, int flags, ...)
{
    static auto* const call = reinterpret_cast<int (*)(int, const char*, int, mode_t)>(::dlsym(RTLD_NEXT, "openat"));
    mode_t mode = 0;
    if ((flags & O_CREAT) != 0) {
        va_list arguments;
        va_start(arguments, flags);
        mode = va_arg(arguments, mode_t);
        va_end(arguments);
    }
    if (const int error = takeFault("openat")) {
        errno = error;
        return -1;
    }
    const int file = call(folder, name, flags, mode);
    if ((flags & (O_CREAT | O_PATH)) == 0 && std::string_view(name).contains(".phosphor-")) {
        runAfterCall("openat");
    }
    return file;
}

/// What openat() is with _FORTIFY_SOURCE, when the compiler does not know the flags. The mode keeps the header from
/// making a call of this function again.
extern "C" __attribute__((visibility("default"))) int __openat_2(int folder, const char* name, int flags)
{
    return openat(folder, name, flags, mode_t(0));
}

extern "C" __attribute__((visibility("default"))) ssize_t read(int file, void* data, size_t size)
{
    static auto* const call = reinterpret_cast<ssize_t (*)(int, void*, size_t)>(::dlsym(RTLD_NEXT, "read"));
    if (const int error = takeFault("read")) {
        errno = error;
        return -1;
    }
    return call(file, data, size);
}

/// What read() is with _FORTIFY_SOURCE.
extern "C" __attribute__((visibility("default"))) ssize_t __read_chk(int file, void* data, size_t size, size_t)
{
    return read(file, data, size);
}

extern "C" __attribute__((visibility("default"))) int statx(int folder, const char* __restrict name, int flags,
                                                            unsigned int mask, struct statx* __restrict info) noexcept
{
    static auto* const call =
        reinterpret_cast<int (*)(int, const char*, int, unsigned int, struct statx*)>(::dlsym(RTLD_NEXT, "statx"));
    if (const int error = takeFault("statx")) {
        errno = error;
        return -1;
    }
    return call(folder, name, flags, mask, info);
}
