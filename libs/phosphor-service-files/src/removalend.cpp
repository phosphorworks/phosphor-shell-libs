// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "removalend.h"

#include "folderplace.h"
#include "nametext.h"

#include <cerrno>

#include <fcntl.h>
#include <linux/magic.h>
#include <sys/stat.h>
#include <sys/vfs.h>

namespace PhosphorServiceFiles {

namespace {

bool canHold(const Descriptor& folder)
{
    struct statfs info{};
    return ::fstatfs(folder.get(), &info) == 0 && info.f_type != NFS_SUPER_MAGIC;
}

} // namespace

Held holdEntry(const Descriptor& folder, const QByteArray& name)
{
    Held held;
    if (canHold(folder)) {
        held.entry = Descriptor(::openat(folder.get(), name.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
        held.before = held.entry.isValid() ? nodeOf(held.entry.get()) : std::unexpected(errno);
    }
    return held;
}

std::expected<void, RemovalFault> endOf(const Descriptor& parent, const QByteArray& name, const Held& held,
                                        const NodeId& expected, RemovalFault fault)
{
    const auto now = freshNodeAt(parent.get(), name);
    if (now && now->id == (held.before ? held.before->id : expected)) {
        fault.error = fault.error == ENOENT ? ESTALE : fault.error;
        return std::unexpected(fault);
    }
    const bool hasLeft = now || now.error() == ENOENT;
    if (held.before) {
        // With more than one link, the one of another place can be the one that went.
        const bool isOnly = S_ISDIR(held.before->mode) || held.before->links == 1;
        if ((hasLeft || isOnly) && isDeleted(held.entry, *held.before)) {
            return {};
        }
        if (hasLeft && hasPlace(held.entry, held.before->id)) {
            fault.error = ESTALE;
            return std::unexpected(fault);
        }
    }
    fault.isUnknown = true;
    return std::unexpected(fault);
}

ActionProblem unknownEnd(int error, const QString& what)
{
    const FileActionError kind = errorOf(error);
    const bool isOfEntry = kind == FileActionError::SourceMissing || kind == FileActionError::FolderUnusable;
    return {.error = isOfEntry ? FileActionError::OtherError : kind,
            .reason = what + QLatin1String(": ") + errorText(error)
                + QLatin1String(". The disk does not tell if it is deleted")};
}

} // namespace PhosphorServiceFiles
