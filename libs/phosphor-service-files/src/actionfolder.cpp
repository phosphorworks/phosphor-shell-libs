// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "actionfolder.h"

#include "folderplace.h"
#include "folderscan.h"
#include "nametext.h"
#include "trashgate.h"

#include <PhosphorServiceFiles/FileName.h>

#include <cerrno>
#include <functional>
#include <utility>

#include <fcntl.h>
#include <linux/magic.h>
#include <sys/stat.h>
#include <sys/vfs.h>

namespace PhosphorServiceFiles {

ActionProblem nameProblem(FileNameError error, const QByteArray& name)
{
    return {.error = FileActionError::InvalidName,
            .reason = quotedName(name) + QLatin1String(" cannot be the name of a file"),
            .nameError = error};
}

std::expected<void, ActionProblem> checkEntryName(const QByteArray& name)
{
    const auto problem = [&name](FileNameError error) {
        return std::unexpected(nameProblem(error, name));
    };
    if (name.isEmpty()) {
        return problem(FileNameError::Empty);
    }
    if (name.contains('/')) {
        return problem(FileNameError::HasSlash);
    }
    if (name.contains('\0')) {
        return problem(FileNameError::HasNul);
    }
    if (name == "." || name == "..") {
        return problem(FileNameError::IsDotOrDotDot);
    }
    if (name.size() > kMaxFileNameBytes) {
        return problem(FileNameError::TooLong);
    }
    return {};
}

std::expected<Descriptor, ActionProblem> openActionFolder(const QString& path, const QString& home)
{
    auto folder = openFolder(path, home);
    if (!folder) {
        return std::unexpected(ActionProblem{.error = FileActionError::FolderUnusable,
                                             .reason = displayText(folder.error().reason),
                                             .folderState = folder.error().state});
    }
    // An action moves files out of this folder, so a test must own it.
    TrashGate::check(*folder);
    return std::move(*folder);
}

namespace {

ActionProblem targetProblem(const QByteArray& name, FolderState state, const QString& why)
{
    return {.error = FileActionError::FolderUnusable,
            .reason = QLatin1String("The folder ") + quotedName(name) + QLatin1String(" ") + why,
            .folderState = state};
}

ActionProblem openProblem(const QByteArray& name, int error)
{
    switch (error) {
    case ENOENT:
    case ELOOP:
        return targetProblem(name, FolderState::Missing, QStringLiteral("is missing"));
    case ENOTDIR:
        return targetProblem(name, FolderState::NotAFolder, QStringLiteral("is not a folder"));
    default:
        return targetProblem(name, FolderState::Unreadable, QLatin1String("cannot be opened: ") + errorText(error));
    }
}

/// What an `errno` value means for the caller.
using Problem = std::function<ActionProblem(int error)>;

std::expected<HeldIcon, ActionProblem> openIcon(const Descriptor& own, const QByteArray& name,
                                                const std::optional<NodeId>& id, const Problem& problemOf)
{
    if (auto valid = checkEntryName(name); !valid) {
        return std::unexpected(std::move(valid.error()));
    }
    Descriptor entry(::openat(own.get(), name.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
    if (!entry.isValid()) {
        return std::unexpected(problemOf(errno));
    }
    const auto node = nodeOf(entry.get());
    if (!node) {
        return std::unexpected(problemOf(node.error()));
    }
    if (node->id != id) {
        const QString now = quotedName(name) + QLatin1String(" is another entry now");
        const QString noId = QLatin1String("the id of ") + quotedName(name) + QLatin1String(" cannot be read");
        return std::unexpected(ActionProblem{.error = FileActionError::ChangedSince,
                                             .reason = QLatin1String("Nothing changed, because ") + (id ? now : noId)});
    }
    return HeldIcon{std::move(entry), *node};
}

} // namespace

bool isAutomount(const Descriptor& folder)
{
    struct statfs info{};
    return ::fstatfs(folder.get(), &info) == 0 && info.f_type == AUTOFS_SUPER_MAGIC;
}

std::expected<Descriptor, ActionProblem> openTargetFolder(const QByteArray& path)
{
    if (!path.startsWith('/') || path.contains('\0')) {
        return std::unexpected(targetProblem(path, FolderState::Missing, QStringLiteral("has no absolute path")));
    }
    Descriptor folder(::openat(AT_FDCWD, path.constData(), O_PATH | O_DIRECTORY | O_CLOEXEC));
    if (!folder.isValid()) {
        return std::unexpected(openProblem(path, errno));
    }
    TrashGate::check(folder);
    return folder;
}

std::expected<HeldIcon, ActionProblem> openEntryIn(const Descriptor& own, const QByteArray& name,
                                                   const std::optional<NodeId>& id)
{
    return openIcon(own, name, id, [&](int error) {
        return systemProblem(own, error, QLatin1String("Cannot read ") + quotedName(name));
    });
}

std::expected<HeldFolder, ActionProblem> openFolderIn(const Descriptor& own, const QByteArray& name,
                                                      const std::optional<NodeId>& id)
{
    // The entry is the target here, so its problem is that of a folder.
    auto held = openIcon(own, name, id, [&](int error) {
        return openProblem(name, error);
    });
    if (!held) {
        return std::unexpected(std::move(held.error()));
    }
    Descriptor entry = std::move(held->entry);
    if (S_ISLNK(held->node.mode)) {
        // From the open link and the open folder, so that both are the ones that the user saw.
        const auto text = linkText(entry);
        if (!text) {
            return std::unexpected(openProblem(name, text.error()));
        }
        entry = Descriptor(::openat(own.get(), text->constData(), O_PATH | O_DIRECTORY | O_CLOEXEC));
        if (!entry.isValid()) {
            return std::unexpected(openProblem(name, errno));
        }
    } else if (!S_ISDIR(held->node.mode)) {
        return std::unexpected(openProblem(name, ENOTDIR));
    } else if (isAutomount(entry)) {
        // The first call mounted nothing, so the row had the id of this empty folder. The next one mounts the disk.
        // Only root can take the mount away in between, and then the name has the folder below it.
        entry = Descriptor(::openat(own.get(), name.constData(), O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        if (!entry.isValid()) {
            return std::unexpected(openProblem(name, errno));
        }
    }
    TrashGate::check(entry);
    auto path = presentPath(entry);
    if (!path) {
        return std::unexpected(openProblem(name, path.error()));
    }
    return HeldFolder{std::move(entry), std::move(*path)};
}

} // namespace PhosphorServiceFiles
