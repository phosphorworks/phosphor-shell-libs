// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "sourceremoval.h"

#include "folderplace.h"
#include "moveplaces.h"
#include "nametext.h"

#include <algorithm>
#include <cerrno>
#include <utility>

#include <fcntl.h>

namespace PhosphorServiceFiles {

namespace {

std::expected<QByteArray, ActionProblem> removeOrKeep(const CopySource& source, const SourceRecord& before,
                                                      const OpenEntry& entry, const CopyTarget& target,
                                                      const CopiedEntry& copy, const std::function<bool()>& shouldStop,
                                                      const std::function<bool()>& isEnding)
{
    const auto end = [&](const QString& why, const MovePlaces& places, const NewEntry& made) {
        const bool isNothingThere = made.isTaken() && places.outcome == FileOutcome::OriginalGone;
        return ActionProblem{.error = isNothingThere ? FileActionError::SourceMissing : FileActionError::SourceKept,
                             .reason = quotedName(source.name) + QLatin1String(" is copied, but ") + why + places.text,
                             .outcome = places.outcome,
                             .isNewComplete = places.isNewComplete,
                             .newName = made.isTaken() ? QByteArray() : copy.name,
                             .canOriginalBeThere = places.canOriginalBeThere};
    };
    // The name that the source has now.
    QByteArray original = source.name;
    // removeRecorded() did not look at the rest.
    bool canMiss = true;
    // Nothing of the source is removed. But another program can have taken all or a part of it away.
    const auto keep = [&](const QString& why, bool isConfirmed = true) {
        const Original found = canMiss ? lookForParts(source.folder, original, entry, before.tree, isEnding)
                                       : lookForOriginal(source.folder, original, entry);
        const NewEntry made = lookAtNew(target, copy);
        return end(why, placesOf(made, found, before.isRead && isConfirmed), made);
    };
    if (const auto synced = syncFolder(target.folder); !synced) {
        ActionProblem problem =
            keep(QLatin1String("the disk did not confirm the copy: ") + errorText(synced.error()), false);
        // Without a new one, there is nothing that its disk can lose.
        problem.writeError = problem.newName.isEmpty() ? FileActionError::NoError : errorOf(synced.error());
        return std::unexpected(std::move(problem));
    }
    // While it is open, no disk gives its number to another entry, or gives it a new one.
    [[maybe_unused]] const Descriptor held(
        ::openat(target.folder.get(), copy.name.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
    // Why the source must stay, or nothing when the new one is surely there.
    const auto lookAtCopy = [&]() -> std::optional<ActionProblem> {
        const auto placed = checkPlace(target);
        const NewEntry made = lookAtNew(target, copy);
        if (made.isTaken()) {
            return keep(QStringLiteral("the old one was not removed"));
        }
        if (!placed) {
            return keep(placed.error().kind == CopyFault::Kind::TargetMoved
                            ? QStringLiteral("the target folder is not at its place any more")
                            : QLatin1String("the target folder could not be read: ") + errorText(placed.error().error));
        }
        if (made.state == NewEntry::State::Unreadable) {
            return keep(QLatin1String("the new one could not be checked: ") + errorText(made.error));
        }
        if (made.state == NewEntry::State::NotSure) {
            return keep(QStringLiteral("this disk cannot confirm that nobody replaced the new one"));
        }
        return std::nullopt;
    };
    if (auto problem = lookAtCopy()) {
        return std::unexpected(std::move(*problem));
    }
    const QString blind = QStringLiteral("its disk cannot show if another program changed the old one");
    if (!before.times.isLater) {
        return std::unexpected(keep(blind));
    }
    const auto after = recordTree(source.folder, source.name, SourceWalk::Specials::Refuse, isEnding);
    if (!after || !before.isRead || *after != before.tree) {
        const bool isRefused = !after && after.error().kind == CopyFault::Kind::Removal;
        const QString why = isRefused
            ? QLatin1String("the old one cannot be removed any more: ") + removalText(after.error().error)
            : !after ? QStringLiteral("the old one could not be read again")
                     : QStringLiteral(
                           "the old one is not as before the copy. Another program changed it, or its disk"
                           " gave a file another number");
        return std::unexpected(keep(why));
    }
    // A cancel after this does not stop the removal, so no half of a folder stays.
    if (shouldStop()) {
        return std::unexpected(keep(QStringLiteral("the call was canceled before the old one was removed")));
    }
    // The comparison can take long, and the user can have deleted the new one since then.
    if (auto problem = lookAtCopy()) {
        return std::unexpected(std::move(*problem));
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
        return std::unexpected(std::move(problem));
    }
    const auto isCopyThere = [&target, &copy] {
        return lookAtNew(target, copy).state == NewEntry::State::There;
    };
    const Removal removal =
        removeRecorded(source.folder, source.name, entry, before.tree, isCopyThere, showsChanges, isEnding);
    if (removal.isGone) {
        return leftFile;
    }
    canMiss = false;
    if (!removal.leftAt.isEmpty()) {
        original = removal.leftAt;
    }
    // The user can have taken the new one away during the removal.
    const NewEntry made = lookAtNew(target, copy);
    const bool isThere = made.state == NewEntry::State::There;
    const auto problemOfRest = [&] {
        if (removal.isLost) {
            return end(QStringLiteral("the disk does not tell if the old one is deleted or has another place"),
                       placesOf(made, Original::Unknown, true), made);
        }
        if (removal.hasRemoved) {
            const bool isComplete = isThere && removal.isRestKnown;
            return end(removal.isElsewhere ? QStringLiteral("the old one got another place during its removal")
                           : isThere       ? QStringLiteral("not all of the old one could be removed")
                                           : QStringLiteral("the new one is gone or could not be checked"),
                       {FileOutcome::OriginalPartial, isComplete, false,
                        outcomeText(FileOutcome::OriginalPartial, isComplete)},
                       made);
        }
        auto gone = isThere ? std::nullopt : lookAtCopy();
        return gone ? *std::move(gone)
                    : keep(removal.isElsewhere ? QStringLiteral("the old one has another place now")
                                               : QStringLiteral("the old one could not be removed"));
    };
    ActionProblem problem = problemOfRest();
    const auto having = [&source](const QByteArray& path) {
        return QLatin1String(freshNodeAt(source.folder.get(), path) ? "has the name " : "can have the name ");
    };
    const auto keepHidden = [&problem](const QByteArray& path) {
        if (isPrivateName(path.sliced(path.lastIndexOf('/') + 1))) {
            problem.hiddenNames.append(path);
            problem.isOriginalHidden = true;
        }
    };
    tellHidden(problem, leftFile);
    if (!removal.leftAt.isEmpty()) {
        problem.leftAt = removal.leftAt;
        problem.reason += QLatin1String(". The old one ") + having(removal.leftAt) + quotedName(removal.leftAt);
        keepHidden(removal.leftAt);
    }
    for (const QByteArray& path : removal.leftInside) {
        keepHidden(source.name + '/' + path);
    }
    if (const qsizetype count = removal.leftInside.size(); count > 0) {
        problem.reason += QLatin1String(". A file of the old one ")
            + having(source.name + '/' + removal.leftInside.constFirst())
            + quotedName(source.name + '/' + removal.leftInside.constFirst());
        if (count > 1) {
            const bool isSeen = std::ranges::all_of(removal.leftInside.sliced(1), [&source](const QByteArray& path) {
                return freshNodeAt(source.folder.get(), source.name + '/' + path).has_value();
            });
            problem.reason += QStringLiteral(", and %1 more %2 another name too")
                                  .arg(count - 1)
                                  .arg(isSeen ? QLatin1String("have") : QLatin1String("can have"));
        }
    }
    return std::unexpected(std::move(problem));
}

} // namespace

std::expected<QByteArray, ActionProblem> removeSource(const CopySource& source, const SourceRecord& before,
                                                      const OpenEntry& entry, const CopyTarget& target,
                                                      const CopiedEntry& copy, const std::function<bool()>& shouldStop,
                                                      const std::function<bool()>& isEnding)
{
    auto removed = removeOrKeep(source, before, entry, target, copy, shouldStop, isEnding);
    if (!removed) {
        // Each reason can come together with a move of the folder.
        removed.error().targetFolder = placeOf(target);
    }
    return removed;
}

} // namespace PhosphorServiceFiles
