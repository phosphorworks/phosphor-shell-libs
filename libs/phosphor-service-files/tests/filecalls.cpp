// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "filecalls.h"

#include <QtGlobal>

#include <cerrno>
#include <cstdarg>
#include <memory>
#include <string>
#include <utility>

#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

FileCalls::Hook s_hook;
bool s_ignoresCase = false;
bool s_hasSameInode = false;
thread_local bool t_isInHook = false;

bool isFaked()
{
    return ::gettid() != ::getpid() && !t_isInHook;
}

/// The error that the hook wants, or 0.
int ask(const char* function, const char* from, const char* to, int flags = 0, int file = -1)
{
    if (!isFaked() || !s_hook) {
        return 0;
    }
    t_isInHook = true;
    const int error = s_hook({function, from, to, flags, file});
    t_isInHook = false;
    return error;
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

int fail(int error)
{
    errno = error;
    return -1;
}

template<typename Function>
Function* real(const char* name)
{
    return reinterpret_cast<Function*>(::dlsym(RTLD_NEXT, name));
}

} // namespace

void FileCalls::setHook(Hook hook)
{
    s_hook = std::move(hook);
}

void FileCalls::setIgnoresCase(bool ignores)
{
    s_ignoresCase = ignores;
}

void FileCalls::setSameInode(bool isSame)
{
    s_hasSameInode = isSame;
}

#define FAKE extern "C" __attribute__((visibility("default"))) int

FAKE renameat2(int oldFolder, const char* from, int newFolder, const char* to, unsigned int flags) noexcept
{
    static auto* const call = real<int(int, const char*, int, const char*, unsigned int)>("renameat2");
    if (const int error = ask("renameat2", from, to)) {
        return fail(error);
    }
    if ((flags & RENAME_NOREPLACE) != 0 && isTaken(newFolder, to)) {
        return fail(EEXIST);
    }
    return call(oldFolder, found(oldFolder, from).c_str(), newFolder, to, flags);
}

FAKE symlinkat(const char* target, int folder, const char* to) noexcept
{
    static auto* const call = real<int(const char*, int, const char*)>("symlinkat");
    if (const int error = ask("symlinkat", "", to)) {
        return fail(error);
    }
    return call(target, folder, to);
}

FAKE mkdirat(int folder, const char* to, mode_t mode) noexcept
{
    static auto* const call = real<int(int, const char*, mode_t)>("mkdirat");
    if (const int error = ask("mkdirat", "", to)) {
        return fail(error);
    }
    if (isTaken(folder, to)) {
        return fail(EEXIST);
    }
    return call(folder, to, mode);
}

FAKE unlinkat(int folder, const char* from, int flags) noexcept
{
    static auto* const call = real<int(int, const char*, int)>("unlinkat");
    if (const int error = ask("unlinkat", from, "")) {
        return fail(error);
    }
    return call(folder, from, flags);
}

FAKE statx(int folder, const char* __restrict from, int flags, unsigned int mask,
           struct statx* __restrict info) noexcept
{
    static auto* const call = real<int(int, const char*, int, unsigned int, struct statx*)>("statx");
    if (from[0] == '\0') {
        return call(folder, from, flags, mask, info);
    }
    if (const int error = ask("statx", from, "", flags)) {
        return fail(error);
    }
    const int result = call(folder, found(folder, from).c_str(), flags, mask, info);
    if (result == 0 && s_hasSameInode && isFaked()) {
        info->stx_ino = 1;
    }
    return result;
}

FAKE openat(int folder, const char* name, int flags, ...)
{
    static auto* const call = real<int(int, const char*, int, mode_t)>("openat");
    mode_t mode = 0;
    const bool makes = (flags & O_CREAT) != 0;
    if (makes) {
        va_list arguments;
        va_start(arguments, flags);
        mode = va_arg(arguments, mode_t);
        va_end(arguments);
    }
    if (const int error = ask("openat", makes ? "" : name, makes ? name : "")) {
        return fail(error);
    }
    return call(folder, name, flags, mode);
}

FAKE fcntl(int file, int command, ...)
{
    static auto* const call = real<int(int, int, ...)>("fcntl");
    va_list arguments;
    va_start(arguments, command);
    void* const argument = va_arg(arguments, void*);
    va_end(arguments);
    const char* const name = command == F_SETSIG ? "F_SETSIG"
        : command == F_SETLEASE                  ? "F_SETLEASE"
        : command == F_GETLEASE                  ? "F_GETLEASE"
                                                 : nullptr;
    if (const int error = name ? ask(name, "", "", 0, file) : 0) {
        return fail(error);
    }
    return call(file, command, argument);
}
