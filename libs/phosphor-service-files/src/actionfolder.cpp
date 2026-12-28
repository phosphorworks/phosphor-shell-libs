// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "actionfolder.h"

#include "folderscan.h"
#include "nametext.h"
#include "trashgate.h"

#include <PhosphorServiceFiles/FileName.h>

#include <cerrno>
#include <utility>

#include <fcntl.h>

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

std::expected<Descriptor, ActionProblem> openTargetFolder(const QByteArray& path)
{
    const auto problem = [&path](FolderState state, const QString& why) {
        return std::unexpected(
            ActionProblem{.error = FileActionError::FolderUnusable,
                          .reason = QLatin1String("The folder ") + quotedName(path) + QLatin1String(" ") + why,
                          .folderState = state});
    };
    if (!path.startsWith('/') || path.contains('\0')) {
        return problem(FolderState::Missing, QStringLiteral("has no absolute path"));
    }
    Descriptor folder(::openat(AT_FDCWD, path.constData(), O_PATH | O_DIRECTORY | O_CLOEXEC));
    if (!folder.isValid()) {
        switch (errno) {
        case ENOENT:
        case ELOOP:
            return problem(FolderState::Missing, QStringLiteral("is missing"));
        case ENOTDIR:
            return problem(FolderState::NotAFolder, QStringLiteral("is not a folder"));
        default:
            return problem(FolderState::Unreadable, QLatin1String("cannot be opened: ") + errorText(errno));
        }
    }
    TrashGate::check(folder);
    return folder;
}

} // namespace PhosphorServiceFiles
