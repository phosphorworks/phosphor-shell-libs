// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "copyfault.h"

#include "folderplace.h"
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
    case ENOSPC:
    case EDQUOT:
        // A move writes the source to its disk before it reads it.
        return {.error = FileActionError::DiskFull,
                .reason =
                    QLatin1String("its own disk is full, so ") + entry + QLatin1String(" cannot be written to it")};
    default:
        return {.error = FileActionError::OtherError,
                .reason = entry + QLatin1String(" cannot be read: ") + errorText(error)};
    }
}

ActionProblem targetProblem(const Descriptor& target, int error, const QString& entry)
{
    ActionProblem problem = systemProblem(target, error, {});
    if (error == ESTALE && whereIs(target) != TargetFolder::Deleted) {
        // It can be about the file of the copy. The next look at the folder tells the rest.
        problem.error = FileActionError::OtherError;
    }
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
        problem.targetFolder = whereIs(target);
        break;
    case FileActionError::InvalidName:
        problem.reason = QLatin1String("the disk cannot take a name as long as that of ") + entry;
        break;
    default:
        if (error == EEXIST) {
            problem.error = FileActionError::Exists;
            problem.reason = QStringLiteral("another entry has its name");
        } else if (error == EFBIG) {
            problem.error = FileActionError::TooLarge;
            problem.reason = entry + QLatin1String(" is too large for the disk");
        } else {
            problem.error = FileActionError::OtherError;
            problem.reason = entry + QLatin1String(" cannot be written: ") + errorText(error);
        }
    }
    return problem;
}

ActionProblem removalProblem(int error, const QString& entry)
{
    const FileActionError kind = errorOf(error);
    const bool isKnown = kind == FileActionError::NoPermission || kind == FileActionError::ReadOnlyDisk
        || kind == FileActionError::DiskFull || kind == FileActionError::NotSupported;
    return {.error = isKnown ? kind : FileActionError::OtherError,
            .reason = entry + QLatin1String(" cannot be removed after the copy: ") + removalText(error)};
}

ActionProblem renameProblem(const Descriptor& target, int error, const QString& entry)
{
    switch (errorOf(error)) {
    case FileActionError::NotSupported:
        return {.error = FileActionError::NotSupported,
                .reason = QStringLiteral("the disk cannot promise to replace no file")};
    case FileActionError::NoPermission:
        return {.error = FileActionError::NoPermission, .reason = QLatin1String("you have no right to move ") + entry};
    case FileActionError::SourceMissing:
        return targetProblem(target, error, entry);
    default:
        if (error == EBUSY) {
            return {.error = FileActionError::OtherMount, .reason = QLatin1String("a disk is mounted at ") + entry};
        }
        return targetProblem(target, error, entry);
    }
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
        return {.error = FileActionError::IntoItself, .reason = QStringLiteral("a folder cannot go into itself")};
    case Kind::OtherMount:
        return {.error = FileActionError::OtherMount, .reason = QLatin1String("another disk is mounted at ") + entry};
    case Kind::SpecialFile:
        return {.error = FileActionError::SpecialFile,
                .reason = entry + QLatin1String(" is a pipe, a socket or a device")};
    case Kind::Changed:
        return {.error = FileActionError::ChangedSince,
                .reason = QLatin1String("another program changed ") + entry + QLatin1String(" at that moment")};
    case Kind::Replaced:
        return {.error = FileActionError::ChangedSince,
                .reason = QLatin1String("another program put its own entry in the place of the new one, with the name ")
                    + quotedName(fault.path)};
    case Kind::TargetMoved:
        return {.error = FileActionError::FolderUnusable,
                .reason = QStringLiteral("the target folder is not at its place any more"),
                .folderState = FolderState::Missing,
                .targetFolder = placeAfter(target, fault)};
    case Kind::PlaceUnknown: {
        ActionProblem problem = targetProblem(target, fault.error, entry);
        if (problem.error == FileActionError::OtherError || problem.error == FileActionError::NoPermission) {
            problem.reason = QLatin1String("the target folder cannot be read: ") + errorText(fault.error);
        }
        problem.targetFolder = placeAfter(target, fault);
        return problem;
    }
    case Kind::Endless:
        return {.error = FileActionError::TooLarge, .reason = entry + QLatin1String(" has no end")};
    case Kind::NameRefused:
        return {.error = FileActionError::InvalidName,
                .reason = QLatin1String("the disk refuses the name of ") + entry,
                .nameError = FileNameError::RefusedByDisk};
    case Kind::NameNotPackable:
        return {.error = FileActionError::NameNotPackable,
                .reason = QLatin1String("no archive can hold the name of ") + entry,
                .refusedName = fault.path.sliced(fault.path.lastIndexOf('/') + 1)};
    case Kind::InsideReplaced:
        return {.error = FileActionError::InsideReplaced,
                .reason = QStringLiteral("it is in the folder that it would replace. Nothing changed")};
    case Kind::NeedsReplaced:
        return {.error = FileActionError::NeedsReplaced,
                .reason = QLatin1String("the same call needs ") + quotedName(fault.path)
                    + QLatin1String(" from the entry that it would replace. Nothing changed")};
    case Kind::TrashInReplaced:
        return {.error = FileActionError::TrashInReplaced,
                .reason = QStringLiteral("your trash is in the folder that it would replace. Nothing changed")};
    case Kind::ReplacedUnknown: {
        const bool hasNoRight = errorOf(fault.error) == FileActionError::NoPermission;
        return {.error = hasNoRight ? FileActionError::NoPermission : FileActionError::OtherError,
                .reason = quotedName(fault.path) + QLatin1String(", which it would replace, cannot be checked: ")
                    + (fault.error != 0 ? errorText(fault.error) : QStringLiteral("another program changed it"))
                    + QLatin1String(". Nothing changed")};
    }
    case Kind::NoTrash:
        return {.error = FileActionError::NoTrash,
                .reason = QStringLiteral("the entry that it would replace has no trash. Nothing changed")};
    case Kind::Removal:
        return removalProblem(fault.error, entry);
    case Kind::Rename:
        return renameProblem(target, fault.error, entry);
    case Kind::CannotPromise:
        return {.error = FileActionError::NotSupported,
                .reason = QStringLiteral("the disk cannot promise to replace no file")};
    case Kind::Canceled:
        break;
    }
    return {.error = FileActionError::Canceled, .reason = QStringLiteral("the call was canceled")};
}

} // namespace

QString removalText(int error)
{
    switch (errorOf(error)) {
    case FileActionError::NoPermission:
        return QStringLiteral("you have no right to do it");
    case FileActionError::ReadOnlyDisk:
        return QStringLiteral("its disk is read-only");
    case FileActionError::DiskFull:
        return QStringLiteral("its disk is full");
    case FileActionError::NotSupported:
        return QStringLiteral("its disk has no safe way");
    default:
        return errorText(error);
    }
}

ActionProblem copyProblem(const Descriptor& target, const CopyFault& fault, const QByteArray& name, bool isMove)
{
    const bool isInside = !fault.path.isEmpty() && fault.path != name;
    ActionProblem problem = problemOf(target, fault, isInside ? quotedName(fault.path) : QStringLiteral("it"));
    problem.reason = quotedName(name) + QLatin1String(isMove ? " is not moved, because " : " is not copied, because ")
        + problem.reason;
    return problem;
}

ActionProblem packProblem(const Descriptor& target, const CopyFault& fault, const QByteArray& archive)
{
    ActionProblem problem =
        problemOf(target, fault, fault.path.isEmpty() ? quotedName(archive) : quotedName(fault.path));
    problem.reason = quotedName(archive) + QLatin1String(" is not made, because ") + problem.reason;
    return problem;
}

TargetFolder placeAfter(const Descriptor& target, const CopyFault& fault)
{
    switch (fault.kind) {
    case CopyFault::Kind::TargetMoved:
        return whereIs(target);
    case CopyFault::Kind::PlaceUnknown:
        // The folder can be at its path, so only a deletion is sure.
        return whereIs(target) == TargetFolder::Deleted ? TargetFolder::Deleted : TargetFolder::NotFound;
    default:
        return TargetFolder::AtItsPlace;
    }
}

bool stopsEachCopy(const CopyFault& fault, const ActionProblem& problem)
{
    if (fault.kind == CopyFault::Kind::TargetMoved) {
        return true;
    }
    return (fault.kind == CopyFault::Kind::Target || fault.kind == CopyFault::Kind::PlaceUnknown)
        && (problem.error == FileActionError::DiskFull || problem.error == FileActionError::ReadOnlyDisk
            || problem.error == FileActionError::FolderUnusable);
}

} // namespace PhosphorServiceFiles
