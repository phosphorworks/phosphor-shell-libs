// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "copyfault.h"

#include "nametext.h"

#include <cerrno>

namespace PhosphorServiceFiles {

namespace {

ActionProblem sourceProblem(int error, const QString& entry)
{
    switch (error) {
    case ENOENT:
    case ENOTDIR:
    case ELOOP:
        return {.error = FileActionError::SourceMissing, .reason = entry + QLatin1String(" is not there any more")};
    case EACCES:
    case EPERM:
        return {.error = FileActionError::NoPermission, .reason = QLatin1String("you have no right to read ") + entry};
    default:
        return {.error = FileActionError::OtherError,
                .reason = entry + QLatin1String(" cannot be read: ") + errorText(error)};
    }
}

ActionProblem targetProblem(const Descriptor& target, int error, const QString& entry)
{
    ActionProblem problem = systemProblem(target, error, {});
    switch (problem.error) {
    case FileActionError::DiskFull:
        problem.reason = QStringLiteral("the disk is full");
        break;
    case FileActionError::ReadOnlyDisk:
        problem.reason = QStringLiteral("the disk is read-only");
        break;
    case FileActionError::NoPermission:
        problem.reason = QStringLiteral("you have no right to write there");
        break;
    case FileActionError::FolderUnusable:
        problem.reason = QStringLiteral("the target folder is gone");
        problem.folderState = FolderState::Missing;
        break;
    case FileActionError::InvalidName:
        problem.reason = QLatin1String("the disk cannot take a name as long as that of ") + entry;
        break;
    default:
        if (error == EFBIG) {
            problem.error = FileActionError::TooLarge;
            problem.reason = entry + QLatin1String(" is too large for the disk");
        } else {
            problem.error = FileActionError::OtherError;
            problem.reason = entry + QLatin1String(" cannot be written: ") + errorText(error);
        }
    }
    return problem;
}

ActionProblem problemOf(const Descriptor& target, const CopyFault& fault, const QString& entry)
{
    using Kind = CopyFault::Kind;
    switch (fault.kind) {
    case Kind::Source:
        return sourceProblem(fault.error, entry);
    case Kind::Target:
        return targetProblem(target, fault.error, entry);
    case Kind::IntoItself:
        return {.error = FileActionError::IntoItself,
                .reason = QStringLiteral("a folder cannot be copied into itself")};
    case Kind::OtherMount:
        return {.error = FileActionError::OtherMount, .reason = QLatin1String("another disk is mounted at ") + entry};
    case Kind::SpecialFile:
        return {.error = FileActionError::SpecialFile,
                .reason = entry + QLatin1String(" is a pipe, a socket or a device")};
    case Kind::Changed:
        return {.error = FileActionError::ChangedSince,
                .reason = QLatin1String("another program changed ") + entry + QLatin1String(" during the copy")};
    case Kind::Replaced:
        return {.error = FileActionError::ChangedSince,
                .reason = QLatin1String("another program put its own entry in the place of the copy, with the name ")
                    + quotedName(fault.path)};
    case Kind::TargetMoved:
        return {.error = FileActionError::FolderUnusable,
                .reason = QStringLiteral("the target folder is not at its place any more"),
                .folderState = FolderState::Missing};
    case Kind::Endless:
        return {.error = FileActionError::TooLarge, .reason = entry + QLatin1String(" has no end")};
    case Kind::NameRefused:
        return {.error = FileActionError::InvalidName,
                .reason = QLatin1String("the disk refuses the name of ") + entry,
                .nameError = FileNameError::RefusedByDisk};
    case Kind::CannotPromise:
        return {.error = FileActionError::NotSupported,
                .reason = QStringLiteral("the disk cannot promise to replace no file")};
    case Kind::Canceled:
        break;
    }
    return {.error = FileActionError::Canceled, .reason = QStringLiteral("the call was canceled")};
}

} // namespace

ActionProblem copyProblem(const Descriptor& target, const CopyFault& fault, const QByteArray& name)
{
    const bool isInside = !fault.path.isEmpty() && fault.path != name;
    ActionProblem problem = problemOf(target, fault, isInside ? quotedName(fault.path) : QStringLiteral("it"));
    problem.reason = quotedName(name) + QLatin1String(" is not copied, because ") + problem.reason;
    return problem;
}

bool stopsEachCopy(const CopyFault& fault, const ActionProblem& problem)
{
    if (fault.kind == CopyFault::Kind::TargetMoved) {
        return true;
    }
    return fault.kind == CopyFault::Kind::Target
        && (problem.error == FileActionError::DiskFull || problem.error == FileActionError::ReadOnlyDisk
            || problem.error == FileActionError::FolderUnusable);
}

} // namespace PhosphorServiceFiles
