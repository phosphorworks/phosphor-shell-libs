// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "actionproblem.h"

#include "folderplace.h"
#include "nametext.h"

#include <cerrno>
#include <utility>

namespace PhosphorServiceFiles {

FileActionError errorOf(int error)
{
    switch (error) {
    case EEXIST:
        return FileActionError::Exists;
    case ENOENT:
        return FileActionError::SourceMissing;
    case EACCES:
    case EPERM:
        return FileActionError::NoPermission;
    case EROFS:
        return FileActionError::ReadOnlyDisk;
    case ENOSPC:
    case EDQUOT:
        return FileActionError::DiskFull;
    case ENAMETOOLONG:
        return FileActionError::InvalidName;
    case ESTALE:
        return FileActionError::FolderUnusable;
    case EINVAL:
    case ENOSYS:
    case EOPNOTSUPP:
        return FileActionError::NotSupported;
    default:
        return FileActionError::OtherError;
    }
}

ActionProblem systemProblem(const Descriptor& folder, int error, const QString& what)
{
    ActionProblem problem{.error = errorOf(error), .reason = what + QLatin1String(": ") + errorText(error)};
    if (problem.error == FileActionError::InvalidName) {
        // The limit of this disk is less than 255 bytes.
        problem.nameError = FileNameError::TooLong;
    }
    if (error == ENOENT && whereIs(folder) == TargetFolder::Deleted) {
        problem.error = FileActionError::FolderUnusable;
        problem.folderState = FolderState::Missing;
        problem.reason = what + QLatin1String(": the folder is gone");
    }
    return problem;
}

ActionProblem changedProblem(const QString& what)
{
    return {.error = FileActionError::ChangedSince,
            .reason = what + QLatin1String(": another program changed or replaced it")};
}

QString outcomeText(FileOutcome outcome, bool isNewComplete)
{
    switch (outcome) {
    case FileOutcome::BothStay:
        return QStringLiteral(", so both exist now");
    case FileOutcome::OriginalPartial:
        return isNewComplete
            ? QStringLiteral(". The new one is complete, and only a part of the old one is still there")
            : QStringLiteral(". Only a part of the old one is still there, and it can have what the new one has not");
    case FileOutcome::OriginalGone:
        return isNewComplete
            ? QStringLiteral(". The new one is complete, and the old one is gone or cannot be read")
            : QStringLiteral(". The old one is gone or cannot be read, and nobody can tell if the new one is complete");
    case FileOutcome::Unchanged:
    case FileOutcome::NewPartial:
        break;
    }
    return {};
}

void tellHidden(ActionProblem& problem, const QByteArray& name)
{
    if (!name.isEmpty()) {
        problem.reason +=
            QLatin1String(". An entry with the hidden name ") + quotedName(name) + QLatin1String(" stays");
        problem.hiddenNames.append(name);
    }
}

FileActionFailure failureOf(const QByteArray& name, ActionProblem problem)
{
    return {.fileName = name,
            .error = problem.error,
            .reason = std::move(problem.reason),
            .isPartial = problem.isPartial,
            .outcome = problem.outcome,
            .isNewComplete = problem.isNewComplete,
            .hiddenNames = std::move(problem.hiddenNames),
            .newName = std::move(problem.newName),
            .targetFolder = problem.targetFolder,
            .writeError = problem.writeError,
            .canBeInTrash = problem.canBeInTrash,
            .canOriginalBeThere = problem.canOriginalBeThere,
            .hasHiddenCopy = problem.hasHiddenCopy,
            .isOriginalHidden = problem.isOriginalHidden,
            .replacedAt = std::move(problem.replacedAt),
            .replacedState = problem.replacedState,
            .refusedName = std::move(problem.refusedName)};
}

} // namespace PhosphorServiceFiles
