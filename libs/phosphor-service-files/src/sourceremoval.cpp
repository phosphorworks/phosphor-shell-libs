// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "sourceremoval.h"

#include "folderplace.h"
#include "nametext.h"

#include <cerrno>

#include <fcntl.h>

namespace PhosphorServiceFiles {

std::optional<ActionProblem> removeSource(const CopySource& source, const SourceRecord& before,
                                          const CopyTarget& target, const CopiedEntry& copy,
                                          const std::function<bool()>& shouldStop,
                                          const std::function<bool()>& isEnding)
{
    // False when another program took the new one away.
    bool isNewThere = true;
    const auto end = [&](FileOutcome outcome, const QString& why, bool isNewComplete = false) {
        return ActionProblem{.error = FileActionError::SourceKept,
                             .reason = quotedName(source.name) + QLatin1String(" is copied, but ") + why
                                 + outcomeText(outcome, isNewComplete),
                             .outcome = outcome,
                             .isNewComplete = isNewComplete,
                             .newName = isNewThere ? copy.name : QByteArray()};
    };
    // The name that the source has now.
    QByteArray original = source.name;
    // Nothing of the source is removed. But another program can have taken it away.
    const auto keep = [&](const QString& why) {
        const auto left = freshNodeAt(source.folder.get(), original);
        const bool isGone = !left && left.error() == ENOENT;
        return end(isGone ? FileOutcome::OriginalGone : FileOutcome::BothStay, why);
    };
    if (const auto synced = syncFolder(target.folder); !synced) {
        return keep(QLatin1String("the disk did not confirm the copy: ") + errorText(synced.error()));
    }
    // While it is open, no disk gives its number to another entry, or gives it a new one.
    [[maybe_unused]] const Descriptor held(
        ::openat(target.folder.get(), copy.name.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
    // It tells if the source has another place, or if it is gone.
    const Descriptor entry(::openat(source.folder.get(), source.name.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
    // From before the comparison, so that a source that is deleted after it is known too.
    const auto opened = nodeOf(entry.get());
    // Why the source must stay, or nothing when the new one is surely there.
    const auto lookAtCopy = [&]() -> std::optional<ActionProblem> {
        const auto placed = checkPlace(target);
        const bool isAway = !placed && placed.error().kind == CopyFault::Kind::TargetMoved;
        const auto made = freshNodeAt(target.folder.get(), copy.name);
        if (!made && made.error() == ENOENT) {
            isNewThere = false;
            ActionProblem problem =
                end(FileOutcome::Unchanged,
                    QStringLiteral("another program took the new one away, so the old one was not removed"));
            problem.targetFolder = isAway ? whereIs(target.folder) : TargetFolder::AtItsPlace;
            return problem;
        }
        if (!placed) {
            ActionProblem problem = keep(QStringLiteral("the target folder is not at its place any more"));
            problem.targetFolder = isAway ? whereIs(target.folder) : TargetFolder::AtItsPlace;
            return problem;
        }
        if (!made) {
            return keep(QLatin1String("the new one could not be checked: ") + errorText(made.error()));
        }
        // Before the comparison, because such a disk can give the copy another number.
        if (!copy.hasSureId) {
            return keep(QStringLiteral("this disk cannot confirm that nobody replaced the new one"));
        }
        if (made->id != copy.node.id) {
            isNewThere = false;
            return end(FileOutcome::Unchanged,
                       QStringLiteral("another program replaced the new one, so the old one was not removed"));
        }
        return std::nullopt;
    };
    if (auto problem = lookAtCopy()) {
        return problem;
    }
    const QString blind = QStringLiteral("its disk cannot show if another program changed the old one");
    if (!before.times.isLater) {
        return keep(blind);
    }
    const auto after = recordTree(source.folder, source.name, SourceWalk::Specials::Refuse, isEnding);
    if (!after && after.error().kind == CopyFault::Kind::Removal) {
        return keep(QLatin1String("the old one cannot be removed any more: ") + removalText(after.error().error));
    }
    if (!after) {
        return keep(QStringLiteral("the old one could not be read again"));
    }
    if (!before.isRead || *after != before.tree) {
        return keep(
            QStringLiteral("the old one is not as before the copy. Another program changed it, or its disk"
                           " gave a file another number"));
    }
    // A cancel after this does not stop the removal, so no half of a folder stays.
    if (shouldStop()) {
        return keep(QStringLiteral("the call was canceled before the old one was removed"));
    }
    // The comparison can take long, and the user can have deleted the new one since then.
    if (auto problem = lookAtCopy()) {
        return problem;
    }
    // The test file of a look, when it stays.
    QByteArray leftFile;
    const auto showsChanges = [&] {
        const auto isBefore = isStillBefore(source.folder, before.times);
        leftFile = isBefore ? QByteArray() : isBefore.error().left;
        return isBefore.value_or(false);
    };
    if (!showsChanges()) {
        ActionProblem problem = keep(blind);
        tellHidden(problem, leftFile);
        return problem;
    }
    const auto isCopyThere = [&target, &copy] {
        const auto made = freshNodeAt(target.folder.get(), copy.name);
        return made && made->id == copy.node.id;
    };
    const Removal removal = removeRecorded(source.folder, source.name, {entry, opened.value_or(Node{})}, before.tree,
                                           isCopyThere, showsChanges, isEnding);
    if (removal.isGone) {
        return std::nullopt;
    }
    if (!removal.leftAt.isEmpty()) {
        original = removal.leftAt;
    }
    // The user can have taken the new one away during the removal.
    const bool isThere = isCopyThere();
    const auto problemOfRest = [&] {
        auto gone = isThere ? std::nullopt : lookAtCopy();
        if (removal.hasRemoved) {
            return end(FileOutcome::OriginalPartial,
                       removal.isElsewhere ? QStringLiteral("the old one got another place during its removal")
                           : isThere       ? QStringLiteral("not all of the old one could be removed")
                                           : QStringLiteral("the new one is gone or could not be checked"),
                       isThere && removal.isRestKnown);
        }
        return gone ? *std::move(gone)
                    : end(FileOutcome::BothStay,
                          removal.isElsewhere ? QStringLiteral("the old one has another place now")
                                              : QStringLiteral("the old one could not be removed"));
    };
    ActionProblem problem = problemOfRest();
    const auto keepHidden = [&problem](const QByteArray& path) {
        if (isPrivateName(path.sliced(path.lastIndexOf('/') + 1))) {
            problem.hiddenNames.append(path);
        }
    };
    tellHidden(problem, leftFile);
    if (!removal.leftAt.isEmpty()) {
        problem.leftAt = removal.leftAt;
        problem.reason += QLatin1String(". The old one has the name ") + quotedName(removal.leftAt);
        keepHidden(removal.leftAt);
    }
    for (const QByteArray& path : removal.leftInside) {
        keepHidden(source.name + '/' + path);
    }
    if (const qsizetype count = removal.leftInside.size(); count > 0) {
        problem.reason += QLatin1String(". A file of the old one has the name ")
            + quotedName(source.name + '/' + removal.leftInside.constFirst());
        if (count > 1) {
            problem.reason += QStringLiteral(", and %1 more have another name too").arg(count - 1);
        }
    }
    return problem;
}

} // namespace PhosphorServiceFiles
