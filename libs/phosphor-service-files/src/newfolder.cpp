// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "newfolder.h"

#include "actionfolder.h"

#include <cerrno>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

DiskOwner testDiskOwner(const Descriptor& folder)
{
    const QByteArray name = privateName();
    const Descriptor file(
        ::openat(folder.get(), name.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    if (!file.isValid()) {
        return {std::unexpected(errno), {}};
    }
    const auto node = nodeOf(file.get());
    const bool isGone = removeOwnFile(folder.get(), name, file.get());
    return {node.transform([](const Node& made) {
                return made.owner;
            }),
            isGone ? QByteArray() : name};
}

std::expected<void, int> checkNewFolder(const Descriptor& folder, const Node& node,
                                        const std::function<std::expected<uid_t, int>()>& ownerOnDisk)
{
    const Listing listing = openListing(folder.get());
    if (!listing) {
        return std::unexpected(errno);
    }
    if (nextName(listing)) {
        return std::unexpected(ESTALE);
    }
    if (errno != 0) {
        return std::unexpected(errno);
    }
    if (node.owner == ::geteuid()) {
        // The folder around it can give it setgid, and that stays.
        const mode_t setgid = node.mode & S_ISGID;
        int error = ::fchmod(folder.get(), 0700 | setgid) == 0 ? 0 : errno;
        if (error == EPERM && setgid != 0) {
            error = ::fchmod(folder.get(), 0700) == 0 ? 0 : errno; // a sandbox can refuse the bit
        }
        // FAT refuses it, and its rights come from the mount.
        const bool isFine = error == 0 || error == EPERM || errorOf(error) == FileActionError::NotSupported;
        return isFine ? std::expected<void, int>() : std::unexpected(error);
    }
    const auto owner = ownerOnDisk();
    if (!owner) {
        return std::unexpected(owner.error());
    }
    return node.owner == *owner ? std::expected<void, int>() : std::unexpected(ESTALE);
}

} // namespace PhosphorServiceFiles
