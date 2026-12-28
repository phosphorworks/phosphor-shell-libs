// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "trashgate.h"

#include <QString>

#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles::TrashGate {

namespace {

constexpr char kRootVariable[] = "PHOSPHOR_SERVICE_FILES_TEST_ROOT";

/// What a descriptor needs for the *at() calls. It needs no right to read.
constexpr int kFolderFlags = O_PATH | O_DIRECTORY | O_CLOEXEC;

bool isIn(const QByteArray& root, const QByteArray& path)
{
    return root.size() > 1 && root.startsWith('/') && (path == root || path.startsWith(QByteArray(root + '/')))
        && !QByteArray(path + '/').contains("/../");
}

[[noreturn]] void stop(const QByteArray& path)
{
    std::fprintf(stderr, "PhosphorServiceFiles: the trash path is outside of the test folder: %s\n", path.constData());
    std::fflush(stderr);
    std::abort();
}

} // namespace

QByteArray testRoot()
{
    if (!qEnvironmentVariableIsSet(kRootVariable)) {
        return {};
    }
    // An empty value forbids each path, as a value does that is no path.
    const QByteArray root = qgetenv(kRootVariable);
    return root.isEmpty() ? QByteArray("none") : root;
}

void check(const QByteArray& path)
{
    if (const QByteArray root = testRoot(); !root.isEmpty() && !isIn(root, path)) {
        stop(path);
    }
}

void check(const Descriptor& folder)
{
    const QByteArray root = testRoot();
    if (root.isEmpty()) {
        return;
    }
    const QByteArray link = "/proc/self/fd/" + QByteArray::number(folder.get());
    QByteArray path(PATH_MAX, Qt::Uninitialized);
    path.truncate(qMax(ssize_t(0), ::readlink(link.constData(), path.data(), size_t(path.size()))));
    if (!isIn(root, path)) {
        stop(path);
    }
}

std::expected<Descriptor, int> openPath(const QByteArray& path)
{
    check(path);
    Descriptor folder(::openat(AT_FDCWD, path.constData(), kFolderFlags));
    if (!folder.isValid()) {
        return std::unexpected(errno);
    }
    check(folder);
    return folder;
}

std::expected<Descriptor, int> openIn(const Descriptor& parent, const QByteArray& name)
{
    Descriptor folder(::openat(parent.get(), name.constData(), kFolderFlags | O_NOFOLLOW));
    if (!folder.isValid()) {
        return std::unexpected(errno);
    }
    check(folder);
    return folder;
}

std::expected<void, int> makeIn(const Descriptor& parent, const QByteArray& name)
{
    check(parent);
    if (::mkdirat(parent.get(), name.constData(), 0700) != 0 && errno != EEXIST) {
        return std::unexpected(errno);
    }
    return {};
}

} // namespace PhosphorServiceFiles::TrashGate
