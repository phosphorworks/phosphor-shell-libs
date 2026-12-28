// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "renamecalls.h"

#include <cerrno>
#include <cstdio>
#include <utility>

#include <dlfcn.h>
#include <sys/types.h>

namespace {

std::function<void()> s_before;
std::function<void()> s_after;
int s_flagError = 0;
int s_ownerError = 0;
int s_syncError = 0;
int s_syncCount = 0;

void runOnce(std::function<void()>& act)
{
    if (const auto run = std::exchange(act, {})) {
        run();
    }
}

} // namespace

void RenameCalls::reset()
{
    s_before = {};
    s_after = {};
    s_flagError = 0;
    s_ownerError = 0;
    s_syncError = 0;
    s_syncCount = 0;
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
        return -1;
    }
    runOnce(s_before);
    const int result = call(fromFolder, from, toFolder, to, flags);
    const int error = errno;
    runOnce(s_after);
    errno = error;
    return result;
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
        return -1;
    }
    return call(file);
}
