// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "trashmove.h"

#include "folderplace.h"
#include "hidings.h"
#include "nametext.h"
#include "removals.h"

#include <QRandomGenerator>

#include <cerrno>
#include <climits>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

/// How many names an entry tries in the trash. The first ones have the numbers
/// from 1, and the others have a random one.
constexpr int kOrderedNames = 100;
constexpr int kMaxNames = 200;

ActionProblem noTrash(const QString& what, const QString& why)
{
    return {.error = FileActionError::NoTrash, .reason = what + QLatin1String(". ") + why};
}

bool isDiskProblem(const ActionProblem& problem)
{
    return problem.error == FileActionError::DiskFull || problem.error == FileActionError::ReadOnlyDisk;
}

/// The problem of a trash that does not open or cannot be made.
ActionProblem openProblem(const Descriptor& folder, const TrashFault& fault, const QString& what)
{
    ActionProblem problem = systemProblem(folder, fault.error, what);
    if (!isDiskProblem(problem)) {
        problem = noTrash(what, fault.reason);
    }
    return problem;
}

/// The problem of an info file that cannot be made.
ActionProblem infoProblem(const Descriptor& folder, int error, const QString& what)
{
    ActionProblem problem = systemProblem(folder, error, what);
    if (!isDiskProblem(problem)) {
        problem = noTrash(what, QLatin1String("The trash takes no info file: ") + errorText(error));
    }
    return problem;
}

/// The problem of the move into the trash.
ActionProblem trashProblem(const Descriptor& folder, const QByteArray& name, int error, const QString& what)
{
    const ActionProblem problem = systemProblem(folder, error, what);
    if (problem.error == FileActionError::NotSupported || error == EXDEV) {
        return noTrash(what,
                       QLatin1String("The disk cannot move it with no copy and no risk to replace a file: ")
                           + errorText(error));
    }
    if (problem.error == FileActionError::SourceMissing && nodeAt(folder.get(), name)) {
        return noTrash(what, QStringLiteral("The trash is gone"));
    }
    return problem;
}

bool isSame(const Node& now, const Node& expected, Compare compare)
{
    return now.id == expected.id
        && (compare == Compare::Identity || (now.size == expected.size && now.modified == expected.modified));
}

/// Where an entry of `name` is after a move that failed.
enum class Fate : quint8 {
    /// It is at its name, and nothing is at the name in the trash.
    NotMoved,
    Moved,
    /// It is at its name, and another entry has the name in the trash.
    NameTaken,
    /// Something can be in the trash.
    Unknown,
};

/// The errors that tell of no change. A disk can give each error after it did the move, so only
/// the names tell what is where.
bool isRefusal(int error)
{
    return error == EEXIST || error == EXDEV;
}

/// The name in the trash was free just before the move.
Fate fateOf(const Descriptor& folder, const QByteArray& name, const Descriptor& files, const QByteArray& trashName,
            const NodeId& id, int error)
{
    const auto there = freshNodeAt(files.get(), trashName);
    const auto old = freshNodeAt(folder.get(), name);
    const bool isAtItsName = old && old->id == id;
    if (!there) {
        // An `emptyTrash()` with an older list can give it a hidden name for a moment. So only
        // the look at the old name proves that it did not move.
        return there.error() == ENOENT && isAtItsName ? Fate::NotMoved : Fate::Unknown;
    }
    if (there->id == id) {
        // A disk can stop between the new name and the removal of the old one.
        const bool isGone = old ? old->id != id : old.error() == ENOENT;
        return isGone ? Fate::Moved : Fate::Unknown;
    }
    if (isAtItsName && error == EEXIST) {
        return Fate::NameTaken;
    }
    // Another program saved it at the old name before the move, or put it into the trash itself.
    return isAtItsName || isRefusal(error) ? Fate::Unknown : Fate::Moved;
}

QString placeText(const TrashedEntry& entry)
{
    return quotedName(pathOf(entry));
}

/// After `Fate::Unknown`: no look finds the entry at its name, or another one in its place in the
/// trash.
bool canBeOnlyInTrash(const Descriptor& folder, const Descriptor& files, const TrashedEntry& entry)
{
    const auto there = freshNodeAt(files.get(), entry.trashName);
    const auto old = freshNodeAt(folder.get(), entry.name);
    return (!there || there->id == entry.id) && !(old && old->id == entry.id);
}

void tellUnknown(ActionProblem& problem, const TrashedEntry& entry)
{
    problem.canBeInTrash = true;
    problem.reason += QLatin1String(". It can be in the trash as ") + placeText(entry);
}

} // namespace

QByteArray pathOf(const TrashedEntry& entry)
{
    return entry.place.path() + '/' + kFilesFolder + '/' + entry.trashName;
}

namespace {

/// Sees if `emptyTrash()` of this process hides the name of an entry, so that the entry can
/// come back there.
class HiddenLook
{
public:
    explicit HiddenLook(const TrashedEntry& entry)
        : m_id(entry.id)
        , m_watch(entry.trashName)
        , m_wasHidden(Removals::shared().isHidden(m_id))
    {
    }
    /// After a look that found nothing.
    [[nodiscard]] bool canComeBack() const
    {
        return m_wasHidden || m_watch.wasHidden() || Removals::shared().isHidden(m_id);
    }

private:
    const NodeId m_id;
    const HidingWatch m_watch;
    const bool m_wasHidden;
};

/// Another disk can be mounted at the same path, and it can have a trash too.
bool isOnDiskOf(const Descriptor& folder, const NodeId& id)
{
    const auto node = nodeOf(folder.get());
    return node && node->id.deviceMajor == id.deviceMajor && node->id.deviceMinor == id.deviceMinor;
}

} // namespace

InTrash findInTrash(const TrashedEntry& entry)
{
    // Before and after the look, because the removal can begin or end during it.
    bool isGoing = Removals::shared().isRunning(entry.id);
    const HiddenLook hidden(entry);
    const auto trash = openTrash(entry.place, WhenMissing::Fail);
    // The library refuses some folders, such as a link in place of the trash. The path can
    // still lead to the entry then.
    const auto now = trash ? freshNodeAt(trash->files.get(), entry.trashName) : freshNodeAt(AT_FDCWD, pathOf(entry));
    isGoing = Removals::shared().isRunning(entry.id) || isGoing;
    if (now && now->id == entry.id) {
        return isGoing ? InTrash::Unknown : InTrash::There;
    }
    if (!now && now.error() != ENOENT && now.error() != ENOTDIR) {
        return InTrash::Unknown;
    }
    if (!hidden.canComeBack()) {
        return trash && isOnDiskOf(trash->files, entry.id) ? InTrash::Gone : InTrash::NoTrash;
    }
    return now || Removals::shared().isKeptHidden(entry.id) ? InTrash::Hidden : InTrash::Unknown;
}

void tellInTrash(ActionProblem& problem, const QString& what, const TrashedEntry& entry)
{
    tellInTrash(problem, what, entry, findInTrash(entry));
}

void tellInTrash(ActionProblem& problem, const QString& what, const TrashedEntry& entry, InTrash found)
{
    if (found == InTrash::Gone) {
        problem.reason += QLatin1String(". ") + what + QLatin1String(" is not in the trash any more");
        problem.replacedState = ReplacedState::NotInTrash;
        return;
    }
    if (found == InTrash::Hidden) {
        problem.reason += QLatin1String(". ") + what + QLatin1String(" is not at its name in the trash just now");
        problem.replacedState = ReplacedState::CanBeInTrash;
        return;
    }
    problem.reason += QLatin1String(". ") + what
        + QLatin1String(found == InTrash::There ? " stays in the trash as " : " can be in the trash as ")
        + placeText(entry);
    problem.replacedAt = pathOf(entry);
    problem.replacedState = found == InTrash::There ? ReplacedState::InTrash : ReplacedState::CanBeInTrash;
}

void tellNotBack(ActionProblem& problem, const TrashedEntry& entry)
{
    // With `leftAt`, something came back, and nobody knows if it was in the trash.
    if (!problem.leftAt.isEmpty()) {
        return;
    }
    const InTrash found = findInTrash(entry);
    if (problem.error == FileActionError::NotInTrash && (found == InTrash::Gone || found == InTrash::Hidden)) {
        // The reason tells it.
        problem.replacedState = found == InTrash::Gone ? ReplacedState::NotInTrash : ReplacedState::CanBeInTrash;
        return;
    }
    tellInTrash(problem, QStringLiteral("It"), entry, found);
}

void forgetReplaced(ActionProblem& problem)
{
    problem.replacedAt.clear();
    problem.replacedState = ReplacedState::NotTold;
}

TrashMove::TrashMove(const Descriptor& folder, const TrashEnvironment& environment)
    : m_folder(folder)
    , m_environment(environment)
{
}

const TrashResult& TrashMove::trash()
{
    if (!m_trash) {
        const auto folder = nodeOf(m_folder.get());
        if (!folder) {
            m_trash = std::unexpected(TrashFault{folder.error(), errorText(folder.error())});
        } else if (isOnHomeDisk(m_environment, *folder)) {
            m_trash = openHomeTrash(m_environment, WhenMissing::Make);
        } else {
            m_trash = openDiskTrash(m_environment, *folder, WhenMissing::Make);
        }
    }
    return *m_trash;
}

std::expected<QByteArray, int> TrashMove::oldPath(const QByteArray& name) const
{
    auto folder = presentPath(m_folder);
    if (!folder) {
        return folder;
    }
    QByteArray path = std::move(*folder);
    path += (path.endsWith('/') ? "" : "/") + name;
    // The path in the trash of a disk starts at the top of the disk, which can
    // have another path tomorrow.
    QByteArray top = (*m_trash)->place.top;
    if (!top.isEmpty() && !top.endsWith('/')) {
        top += '/';
    }
    return !top.isEmpty() && path.startsWith(top) ? path.sliced(top.size()) : path;
}

std::expected<TrashedEntry, ActionProblem> TrashMove::move(const QByteArray& name, const Node& expected,
                                                           Compare compare)
{
    const QString what = QLatin1String("Cannot move ") + quotedName(name) + QLatin1String(" to the trash");
    const NumberedName numbered = numberedName(name, S_ISDIR(expected.mode));
    for (int attempt = 1; attempt <= kMaxNames; ++attempt) {
        if (!trash()) {
            return std::unexpected(openProblem(m_folder, trash().error(), what));
        }
        const TrashFolder& to = *trash();
        const auto path = oldPath(name);
        if (!path) {
            return std::unexpected(systemProblem(m_folder, path.error(), what));
        }
        const int number =
            attempt <= kOrderedNames ? attempt : QRandomGenerator::system()->bounded(kOrderedNames, INT_MAX);
        TrashedEntry moved{to.place, name, numbered.withNumber(number, kMaxTrashNameBytes), expected.id, {}};
        // The new info file reserves the name. Its entry comes after it, so no
        // entry is without its origin.
        auto info = writeInfoUnsure(to.info, moved.trashName, infoText(*path));
        if (!info) {
            if (info.error().error == EEXIST) {
                continue;
            }
            ActionProblem problem = infoProblem(m_folder, info.error().error, what);
            tellLeft(problem, info.error().left);
            return std::unexpected(std::move(problem));
        }
        moved.info = info->id;
        // An entry with no info file can have the name already. So after the rename, what is
        // there came with it.
        const auto there = freshNodeAt(to.files.get(), moved.trashName);
        const bool isFree = !there && there.error() == ENOENT;
        const HidingWatch watch(moved.trashName);
        const auto done = isFree ? moveNoReplace(m_folder.get(), name, to.files.get(), moved.trashName)
                                 : std::unexpected(there ? EEXIST : there.error());
        const Fate fate = done ? Fate::Moved
            : !isFree          ? Fate::NotMoved
                               : fateOf(m_folder, name, to.files, moved.trashName, expected.id, done.error());
        if (fate == Fate::NameTaken) {
            // The info file stays. When the disk did the move before another program brought the
            // right file back, only this tells that the entry is doubtful.
            continue;
        }
        if (fate == Fate::Unknown) {
            // The info file stays, because only it tells the old place.
            ActionProblem problem = isRefusal(done.error())
                ? ActionProblem{.reason = what + QLatin1String(". The disk does not tell if it did that")}
                : trashProblem(m_folder, name, done.error(), what);
            tellUnknown(problem, moved);
            problem.isAway = true;
            if (canBeOnlyInTrash(m_folder, to.files, moved)) {
                problem.replacedAt = pathOf(moved);
                problem.replacedState = ReplacedState::CanBeInTrash;
            }
            return std::unexpected(std::move(problem));
        }
        if (fate == Fate::Moved) {
            const auto looked = checkMoved(moved, std::move(*info), expected, compare, watch, what);
            if (!looked) {
                return std::unexpected(looked.error());
            }
            moved.lookError = *looked;
            return moved;
        }
        // Another file can have gone in place of the entry, and an `emptyTrash()` hid it.
        const bool isInfoGone =
            !(isFree && watch.wasHidden()) && removeInfo(to.info, moved.trashName, std::move(*info));
        if (done.error() == EXDEV && to.place.top.isEmpty()) {
            // One disk can have more than one mount, and no file can move
            // between them.
            const auto folder = nodeOf(m_folder.get());
            m_trash = folder ? openDiskTrash(m_environment, *folder, WhenMissing::Make)
                             : std::unexpected(TrashFault{folder.error(), errorText(folder.error())});
            attempt = 0; // each name is free again
        } else if (done.error() != EEXIST) {
            ActionProblem problem = trashProblem(m_folder, name, done.error(), what);
            tellLeft(problem, isInfoGone ? QByteArray() : infoName(moved.trashName));
            return std::unexpected(std::move(problem));
        }
    }
    return std::unexpected(noTrash(what, QStringLiteral("Each name in the trash is taken")));
}

std::expected<int, ActionProblem> TrashMove::checkMoved(const TrashedEntry& moved, OwnInfo info, const Node& expected,
                                                        Compare compare, const HidingWatch& watch,
                                                        const QString& what) const
{
    const TrashFolder& to = **m_trash;
    const auto now = freshNodeAt(to.files.get(), moved.trashName);
    if (!now) {
        // When it is not there, another program emptied the trash already.
        return now.error() == ENOENT ? 0 : now.error();
    }
    if (isSame(*now, expected, compare)) {
        confirmInfo(info);
        return 0;
    }
    ActionProblem problem = changedProblem(what);
    const auto back = moveNoReplace(to.files.get(), moved.trashName, m_folder.get(), moved.name);
    const auto left = back ? std::unexpected(ENOENT) : freshNodeAt(to.files.get(), moved.trashName);
    const auto old = back ? *now : freshNodeAt(m_folder.get(), moved.name);
    const bool isBack = left.error_or(0) == ENOENT && old && old->id == now->id;
    // Only the expected entry can have its place in `replacedAt`.
    const bool isExpected = left ? left->id == moved.id : now->id == moved.id;
    problem.isAway = !isBack || watch.wasHidden();
    if (left && isExpected) {
        tellInTrash(problem, QStringLiteral("It"), moved, InTrash::There);
    } else if (left) {
        problem.reason += QLatin1String(". The new one is in the trash as ") + placeText(moved);
    } else if (!problem.isAway) {
        if (!removeInfo(to.info, moved.trashName, std::move(info))) {
            tellLeft(problem, infoName(moved.trashName));
        }
    } else {
        // An `emptyTrash()` with an older list can give it a hidden name for a moment. Then the
        // way back can have found the file of a third program.
        tellUnknown(problem, moved);
        if (isExpected && canBeOnlyInTrash(m_folder, to.files, moved)) {
            problem.replacedAt = pathOf(moved);
            problem.replacedState = ReplacedState::CanBeInTrash;
        }
    }
    return std::unexpected(std::move(problem));
}

std::expected<void, ActionProblem> undoToTrash(TrashMove& trash, const Descriptor& folder, const QByteArray& name,
                                               const Node& expected, Compare compare)
{
    auto moved = trash.move(name, expected, compare);
    if (!moved) {
        forgetReplaced(moved.error());
        return std::unexpected(std::move(moved.error()));
    }
    if (moved->lookError != 0) {
        ActionProblem problem =
            systemProblem(folder, moved->lookError, QLatin1String("Cannot look at ") + quotedName(name));
        tellUnknown(problem, *moved);
        return std::unexpected(std::move(problem));
    }
    return {};
}

std::expected<void, ActionProblem> restoreEntry(const Descriptor& folder, const TrashedEntry& entry)
{
    const QString what =
        QLatin1String("Cannot bring ") + quotedName(entry.name) + QLatin1String(" back from the trash");
    const auto gone = [&what](const QString& why) {
        return std::unexpected(
            ActionProblem{.error = FileActionError::NotInTrash, .reason = what + QLatin1String(". ") + why});
    };
    const HiddenLook hidden(entry);
    const auto goneNow = [&] {
        const bool isGone = !hidden.canComeBack() && findInTrash(entry) == InTrash::Gone;
        return gone(isGone ? QStringLiteral("It is not in the trash any more")
                           : QStringLiteral("It is not at its name in the trash just now"));
    };
    const auto trash = openTrash(entry.place, WhenMissing::Fail);
    if (!trash) {
        const TrashFault& fault = trash.error();
        if (fault.isNoTrash() && findInTrash(entry) == InTrash::NoTrash) {
            return gone(fault.reason);
        }
        // These errors of the trash say nothing about the folder.
        ActionProblem problem = fault.isNoTrash() ? ActionProblem{} : systemProblem(folder, fault.error, what);
        problem.reason = what + QLatin1String(". ") + fault.reason;
        return std::unexpected(std::move(problem));
    }
    // While it is open, it tells its place after the move.
    const Descriptor held(::openat(trash->files.get(), entry.trashName.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
    const auto before = held.isValid() ? nodeOf(held.get()) : std::unexpected(errno);
    if (!before && before.error() != ENOENT) {
        return std::unexpected(systemProblem(folder, before.error(), what));
    }
    if (!before) {
        return goneNow();
    }
    if (before->id != entry.id) {
        return std::unexpected(changedProblem(what));
    }
    const auto moved = Removals::shared().moveBack(entry.id, [&] {
        return moveKnown(trash->files.get(), entry.trashName, folder.get(), entry.name, entry.id);
    });
    if (!moved) {
        return gone(QStringLiteral("The trash is emptied, and it goes just now"));
    }
    if (!*moved) {
        ActionProblem problem = systemProblem(folder, moved->error(), what);
        if (problem.error == FileActionError::SourceMissing) {
            return goneNow();
        }
        // The disk can have done it, with this entry or with one that another program put there.
        if (moved->error() != EEXIST && !canBeThere(trash->files.get(), entry.trashName)
            && canBeThere(folder.get(), entry.name)) {
            problem.leftAt = entry.name;
            if (hidden.canComeBack()) {
                problem.reason += QLatin1String(". It is not at its name in the trash just now");
            } else {
                removeInfo(trash->info, entry.trashName, entry.info);
                problem.reason += QLatin1String(". It is not in the trash any more");
            }
            problem.reason += QLatin1String(". It or another file can have its name now");
        }
        return std::unexpected(std::move(problem));
    }
    const auto after = freshNodeAt(folder.get(), entry.name);
    // The info file can be that of an entry that another program put there just now.
    if (!canBeThere(trash->files.get(), entry.trashName)) {
        removeInfo(trash->info, entry.trashName, entry.info);
    }
    // When the entry was in the folder, a program saved the file after that. Else another
    // program put its own entry into the trash before the move. That one stays here, because it
    // can be a save too.
    if (after && after->id != entry.id && !hasLastPlaceIn(folder, held)) {
        ActionProblem problem = changedProblem(what);
        problem.leftAt = entry.name;
        problem.reason += QLatin1String(". Another file has the name now");
        return std::unexpected(std::move(problem));
    }
    return {};
}

} // namespace PhosphorServiceFiles
