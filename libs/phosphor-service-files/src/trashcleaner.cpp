// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "trashcleaner.h"

#include "hidings.h"
#include "nametext.h"
#include "removals.h"
#include "trashinfo.h"
#include "treeremoval.h"
#include "treesize.h"

#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QLoggingCategory>
#include <QScopeGuard>

#include <cerrno>
#include <functional>
#include <tuple>
#include <utility>

#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

Q_LOGGING_CATEGORY(lcEmptyTrash, "phosphor.service.files.trash", QtWarningMsg)

/// The info file of an entry that has none, while the entry gets its hidden name.
const QByteArray kNoOrigin = QByteArrayLiteral("[Trash Info]\n");
/// The least time between two signals of the progress.
constexpr int kProgressMs = 100;
/// The user waits for the question while the size is counted.
constexpr int kMaxCountMs = 2000;
/// How many names an entry tries that cannot have its own one again.
constexpr int kMaxNames = 1000;

bool isNoSpace(int error)
{
    return error == ENOSPC || error == EDQUOT;
}

QString removalText(const TrashFolder& trash, const QByteArray& name)
{
    return QLatin1String("Cannot remove ") + quotedName(trash.place.path() + "/files/" + name);
}

ActionProblem removalProblem(const TrashFolder& trash, int error, const QString& what)
{
    switch (error) {
    case ECANCELED:
        return {.error = FileActionError::Canceled, .reason = what + QLatin1String(": the call was canceled")};
    case EXDEV:
        return {.error = FileActionError::OtherError,
                .reason = what + QLatin1String(": another disk is mounted in it")};
    case ESTALE:
    case ENOTEMPTY:
    case EEXIST:
        return changedProblem(what);
    default:
        return systemProblem(trash.files, error, what);
    }
}

/// `left` is a later look at the name. It can find an entry that the first look did not see.
RemovalFault lookedAgain(RemovalFault fault, const std::expected<Node, int>& left, const NodeId& id)
{
    fault.isUnknown = fault.isUnknown && !(left && left->id == id);
    return fault;
}

/// The removal of the entry itself failed. When nobody can tell if the entry is deleted, the
/// reason says that, and it does not say that another program did something.
ActionProblem faultProblem(const TrashFolder& trash, const RemovalFault& fault, bool isGone, const QString& what)
{
    if (!fault.isUnknown) {
        return isGone ? changedProblem(what) : removalProblem(trash, fault.error, what);
    }
    const FileActionError error = errorOf(fault.error);
    const bool isOfEntry = error == FileActionError::SourceMissing || error == FileActionError::FolderUnusable;
    return {.error = isOfEntry ? FileActionError::OtherError : error,
            .reason = what + QLatin1String(": ") + errorText(fault.error)
                + QLatin1String(". The disk does not tell if it is deleted")};
}

enum class Look : quint8 {
    /// It is the entry of the list, with the same info file.
    Same,
    Changed,
    Gone,
};

/// Compares what is there with the list. `entryName` is where the entry is now,
/// and its first info file is still at the name of the list.
std::expected<Look, int> look(const TrashFolder& trash, const TrashList::Entry& entry, const QByteArray& entryName)
{
    const auto node = freshNodeAt(trash.files.get(), entryName);
    if (!node) {
        return node.error() == ENOENT ? std::expected<Look, int>(Look::Gone) : std::unexpected(node.error());
    }
    const auto info = infoOf(trash.info, entry.name);
    if (!info) {
        return std::unexpected(info.error());
    }
    return node->id == entry.id && *info == entry.info ? Look::Same : Look::Changed;
}

/// Refuses an entry that this library possibly put into the trash by mistake. Only the user can
/// tell if it belongs there.
std::expected<void, ActionProblem> checkSure(const TrashFolder& trash, const TrashList::Entry& entry,
                                             const QString& what)
{
    const auto isDoubtful =
        entry.info ? isUnsure(trash.info, entry.name, *entry.info) : std::expected<bool, int>(false);
    if (!isDoubtful && isDoubtful.error() != ESTALE) {
        return std::unexpected(
            removalProblem(trash, isDoubtful.error(), what + QLatin1String(". Its info file cannot be read")));
    }
    if (!isDoubtful) {
        return std::unexpected(changedProblem(what));
    }
    if (*isDoubtful) {
        return std::unexpected(ActionProblem{
            .reason = what + QLatin1String(". It stays, because it is not sure that it belongs in the trash"),
            .isUnsure = true});
    }
    return {};
}

/// Gives an entry its private name. The disk can do it and report an error.
std::expected<void, int> takeName(const TrashFolder& trash, const QByteArray& name, const QByteArray& aside)
{
    const auto moved = moveNoReplace(trash.files.get(), name, aside);
    if (moved || errorOf(moved.error()) != FileActionError::NotSupported) {
        return moved;
    }
    // Another program made this trash on a disk with no safe rename. The private
    // name is random, so nothing can have it.
    const auto taken = nodeAt(trash.files.get(), aside);
    if (taken || taken.error() != ENOENT) {
        return moved;
    }
    if (::renameat(trash.files.get(), name.constData(), trash.files.get(), aside.constData()) != 0) {
        return std::unexpected(errno);
    }
    return {};
}

/// Gives an entry its name again, with its info file. `asideInfo` is the one with the private
/// name. When another entry or another info file has the name, the entry gets a number. The result
/// is the name, or empty when the entry keeps its private name. Adds to the reason what stays.
QByteArray giveNameBack(const TrashFolder& trash, const QByteArray& aside, std::optional<OwnInfo> asideInfo,
                        const TrashList::Entry& entry, ActionProblem& problem)
{
    const NumberedName numbered = numberedName(entry.name, entry.isFolder);
    for (int number = 1; number <= kMaxNames; ++number) {
        const QByteArray name = number == 1 ? entry.name : numbered.withNumber(number, kMaxTrashNameBytes);
        if (freshNodeAt(trash.files.get(), name)) {
            continue; // no info file is made for the entry of another program
        }
        std::optional<OwnInfo> info;
        if (trash.info.isValid()) {
            // An entry with no info file has an empty one until the move is over. So no other
            // program makes its own one for the name.
            auto made =
                asideInfo ? copyInfo(trash.info, aside, asideInfo->id, name) : writeInfo(trash.info, name, kNoOrigin);
            if (made) {
                info = std::move(*made);
            } else if (made.error().error == EEXIST) {
                continue;
            } else {
                tellLeft(problem, made.error().left);
                if (asideInfo || number > 1) {
                    break;
                }
            }
        }
        const auto moved = moveKnown(trash.files.get(), aside, trash.files.get(), name, entry.id);
        if (moved) {
            const QByteArray& old = asideInfo ? aside : name;
            auto& oldInfo = asideInfo ? asideInfo : info;
            if (oldInfo && !removeInfo(trash.info, old, std::move(*oldInfo))) {
                tellLeft(problem, infoName(old));
            }
            return name;
        }
        // The disk can also have stopped between the two names. An entry keeps its info file then.
        const auto there = freshNodeAt(trash.files.get(), name);
        const bool isFree = there ? there->id != entry.id : there.error() == ENOENT;
        const bool isInfoGone = !info || (isFree && removeInfo(trash.info, name, std::move(*info)));
        if (!isInfoGone) {
            tellLeft(problem, infoName(name));
        }
        if (moved.error() != EEXIST || !isFree || !isInfoGone) {
            break;
        }
    }
    if (asideInfo) {
        tellLeft(problem, infoName(aside)); // it stays, because the entry can have the hidden name
    }
    return {};
}

/// Logs it too, because nobody gets the result after the end of the object.
void tellPrivateName(ActionProblem& problem, const TrashFolder& trash, const QByteArray& aside)
{
    problem.leftAt = aside;
    const bool isSure = freshNodeAt(trash.files.get(), aside).has_value();
    problem.reason += QLatin1String(isSure ? ". It has the name " : ". It can have the name ") + quotedName(aside)
        + QLatin1String(" now");
    qCWarning(lcEmptyTrash).noquote() << problem.reason;
}

/// The entry is still in the trash after its removal failed.
void tellPart(ActionProblem& problem, const RemovalFault& fault, const NodeId& id)
{
    if (fault.isPartial) {
        Removals::shared().setPartial(id);
    }
    // The files can also be gone since an earlier call.
    if (Removals::shared().isPartial(id)) {
        problem.isPartial = true;
        problem.reason += QLatin1String(". Files of it are gone");
    }
}

/// The removal failed before its first file. An earlier call can have removed
/// files of the entry, when it is still the one at the name.
void tellEarlierPart(ActionProblem& problem, const TrashFolder& trash, const TrashList::Entry& entry)
{
    const auto node = nodeAt(trash.files.get(), entry.name);
    if (!problem.isPartial && node && node->id == entry.id) {
        tellPart(problem, {}, entry.id);
    }
}

FileActionFailure failure(const QByteArray& name, ActionProblem problem)
{
    return {.fileName = name,
            .error = problem.error,
            .reason = std::move(problem.reason),
            .isPartial = problem.isPartial,
            .isUnsure = problem.isUnsure};
}

/// The entry of the list is in the trash, at its name or at the hidden name of the failure.
bool isStillThere(const TrashFolder& trash, const TrashList::Entry& entry, const ActionProblem& problem)
{
    const auto isAt = [&](const QByteArray& name) {
        const auto node = freshNodeAt(trash.files.get(), name);
        return node && node->id == entry.id;
    };
    return isAt(entry.name) || (!problem.leftAt.isEmpty() && isAt(problem.leftAt));
}

/// Reads what is in a trash. After an error, the list has what could be read.
int readEntries(const TrashFolder& trash, std::vector<TrashList::Entry>& entries,
                const std::function<bool()>& shouldStop)
{
    const Listing listing = openListing(trash.files.get());
    int error = listing ? 0 : errno;
    while (listing && !shouldStop()) {
        const char* const name = nextName(listing);
        if (!name) {
            return errno != 0 ? errno : error;
        }
        const auto node = nodeAt(trash.files.get(), name);
        const auto info = node ? infoOf(trash.info, name) : std::unexpected(node.error());
        if (info) {
            entries.push_back({name, node->id, *info, S_ISDIR(node->mode)});
        } else if (info.error() != ENOENT) {
            error = info.error();
        }
    }
    return error;
}

/// The size of all entries, or nothing when a part is missing. `folders` are the open
/// folders of `trashes`, in the same order.
std::optional<quint64> sizeOf(const std::vector<TrashFolder>& folders, const std::vector<TrashList::Trash>& trashes,
                              const std::function<bool()>& shouldStop)
{
    std::optional<quint64> size = 0;
    for (std::size_t i = 0; i < trashes.size(); ++i) {
        for (const TrashList::Entry& entry : trashes[i].entries) {
            const auto more = sizeOfTree(folders[i].files, entry.name, entry.id, shouldStop);
            size = more ? addSizes(*size, *more) : std::nullopt;
            if (!size || shouldStop()) {
                return std::nullopt;
            }
        }
    }
    return size;
}

} // namespace

TrashCleaner::TrashCleaner(std::shared_ptr<const std::atomic<bool>> canceled)
    : m_canceled(std::move(canceled))
{
}

bool TrashCleaner::shouldStop(const CleanRequest& request) const
{
    return *m_canceled || *request.stop;
}

void TrashCleaner::run(const CleanRequest& request)
{
    if (*m_canceled) {
        return;
    }
    FileActionResult result = request.action == FileAction::ListTrash ? list(request) : empty(request);
    if (*m_canceled) {
        return;
    }
    result.id = request.id;
    result.action = request.action;
    if (result.error == FileActionError::NoError && !result.failures.isEmpty()) {
        result.error = result.failures.constFirst().error;
        result.reason = result.failures.constFirst().reason;
    }
    Q_EMIT finished(result);
}

FileActionResult TrashCleaner::list(const CleanRequest& request)
{
    m_list.reset();
    FileActionResult result;
    TrashList list{request.id, {}};
    AllTrash found = openEachTrash(request.environment);
    for (auto& [place, fault] : found.faults) {
        result.failures.append({place.path(), errorOf(fault.error), std::move(fault.reason)});
    }
    for (const TrashFolder& trash : found.folders) {
        const auto files = nodeOf(trash.files.get());
        TrashList::Trash listed{trash.place, files.value_or(Node{}).id, {}};
        const int error = files ? readEntries(trash, listed.entries,
                                              [this, &request] {
                                                  return shouldStop(request);
                                              })
                                : files.error();
        if (error != 0) {
            const QString what = QLatin1String("Cannot read the trash ") + quotedName(trash.place.path());
            result.failures.append(failure(trash.place.path(), systemProblem(trash.files, error, what)));
        }
        result.count += listed.entries.size();
        list.trashes.push_back(std::move(listed));
    }
    std::optional<quint64> size;
    if (result.failures.isEmpty() && found.isComplete) {
        const QDeadlineTimer end(kMaxCountMs);
        size = sizeOf(found.folders, list.trashes, [&] {
            return end.hasExpired() || shouldStop(request);
        });
    }
    if (shouldStop(request)) {
        result.count = 0;
        result.error = FileActionError::Canceled;
        result.reason = QStringLiteral("The call was canceled");
        return result;
    }
    result.isSizeKnown = size.has_value();
    result.size = size.value_or(0);
    m_list = std::move(list);
    return result;
}

FileActionResult TrashCleaner::empty(const CleanRequest& request)
{
    FileActionResult result;
    if (!m_list || m_list->id != request.list) {
        result.error = FileActionError::UnknownList;
        result.reason = QStringLiteral(
                            "There is no list of the trash with the id %1. Only the newest list counts, and "
                            "only once")
                            .arg(request.list);
        return result;
    }
    const TrashList list = *std::exchange(m_list, std::nullopt);

    quint64 total = 0;
    for (const TrashList::Trash& trash : list.trashes) {
        total += trash.entries.size();
    }
    quint64 done = 0;
    bool isStopped = false;
    Q_EMIT progress(request.id, done, total);
    QElapsedTimer sinceSignal;
    sinceSignal.start();

    struct Item
    {
        std::size_t trash = 0;
        const TrashList::Entry* entry = nullptr;
    };
    using Way = Removed (TrashCleaner::*)(const TrashFolder&, const TrashList::Entry&, const CleanRequest&) const;
    // Why nothing more goes in a trash. Each entry that is left in it has this failure.
    std::vector<std::optional<ActionProblem>> lost(list.trashes.size());

    std::vector<Item> withUndo;
    /// False when the entry waits for space, and nothing is told about it yet. An entry that an
    /// undo has goes to `withUndo`.
    const auto remove = [&](const Item& item, Way way) {
        const TrashList::Trash& listed = list.trashes[item.trash];
        std::optional<ActionProblem>& loss = lost[item.trash];
        if (!loss) {
            // Each time from its path. Another program can move the whole trash
            // away to keep it.
            const auto trash = openTrash(listed.place, WhenMissing::Fail);
            const auto files = trash ? nodeOf(trash->files.get()) : std::unexpected(ENOENT);
            if (!files || files->id != listed.files) {
                const QString what = QLatin1String("Cannot go on in the trash ") + quotedName(listed.place.path());
                loss = changedProblem(what);
                if (!trash && !trash.error().isNoTrash()) {
                    loss = ActionProblem{.error = errorOf(trash.error().error), .reason = trash.error().reason};
                }
            } else if (Removed removed = (this->*way)(*trash, *item.entry, request); !removed) {
                if (removed.error().later == Later::NeedsSpace) {
                    return false;
                }
                if (removed.error().later == Later::HasUndo) {
                    withUndo.push_back(item);
                    return true;
                }
                ActionProblem& problem = removed.error().problem;
                isStopped = problem.error == FileActionError::Canceled;
                tellEarlierPart(problem, *trash, *item.entry);
                const bool isThere = isStillThere(*trash, *item.entry, problem);
                result.failures.append(failure(item.entry->name, std::move(problem)));
                result.failures.last().isInTrash = isThere;
                if (isStopped) {
                    return true;
                }
            }
        }
        if (loss) {
            result.failures.append(failure(item.entry->name, *loss));
        }
        ++done;
        if (sinceSignal.hasExpired(kProgressMs)) {
            Q_EMIT progress(request.id, done, total);
            sinceSignal.start();
        }
        return true;
    };
    const auto goesOn = [&] {
        isStopped = isStopped || shouldStop(request);
        return !isStopped;
    };

    std::vector<Item> files;
    std::vector<Item> folders;
    for (std::size_t i = 0; i < list.trashes.size(); ++i) {
        for (const TrashList::Entry& entry : list.trashes[i].entries) {
            if (!goesOn()) {
                break;
            }
            if (!remove({i, &entry}, &TrashCleaner::removeAside)) {
                (entry.isFolder ? folders : files).push_back({i, &entry});
            }
        }
    }
    // The disk is full. A file that goes gives space, and one call removes it.
    for (const Item& item : files) {
        if (!goesOn()) {
            break;
        }
        remove(item, &TrashCleaner::removeDirectly);
    }
    // A folder takes many calls, so it goes without a private name only when
    // nothing else gives space.
    std::vector<Item> left;
    for (const Item& item : folders) {
        if (!goesOn()) {
            break;
        }
        if (!remove(item, &TrashCleaner::removeAside)) {
            left.push_back(item);
        }
    }
    for (std::size_t i = 0; i < left.size() && goesOn(); ++i) {
        // The first one gives space for the names of the others.
        if (i == 0 || !remove(left[i], &TrashCleaner::removeAside)) {
            remove(left[i], &TrashCleaner::removeDirectly);
        }
    }
    if (!withUndo.empty()) {
        Q_EMIT progress(request.id, done, total); // the wait can be long
    }
    // Last, so that no other entry waits for an undo.
    for (const Item& item : withUndo) {
        const bool isOver = Removals::shared().waitForUndo(item.entry->id, [&] {
            return !goesOn();
        });
        if (!isOver || !goesOn()) {
            break;
        }
        remove(item, &TrashCleaner::lookAfterUndo);
    }

    Q_EMIT progress(request.id, done, total);
    if (done < total) {
        result.error = FileActionError::Canceled;
        result.reason = QStringLiteral("The call was canceled. %1 of %2 entries are done").arg(done).arg(total);
    }
    return result;
}

TrashCleaner::Removed TrashCleaner::removeAside(const TrashFolder& trash, const TrashList::Entry& entry,
                                                const CleanRequest& request) const
{
    const QString what = removalText(trash, entry.name);
    const auto refuse = [](ActionProblem problem) {
        return std::unexpected(Refusal{std::move(problem)});
    };
    // Until the end, because the entry can come back to its name after a failure or a stop. No undo
    // gets it during that time.
    if (!Removals::shared().hide(entry.id)) {
        return std::unexpected(Refusal{.problem = {}, .later = Later::HasUndo});
    }
    const auto show = qScopeGuard([&entry] {
        Removals::shared().show(entry.id);
    });
    const auto before = look(trash, entry, entry.name);
    if (!before) {
        return refuse(removalProblem(trash, before.error(), what));
    }
    if (*before == Look::Gone) {
        return {}; // another program removed it, or it is back at its old place
    }
    if (*before == Look::Changed) {
        return refuse(changedProblem(what));
    }
    if (auto sure = checkSure(trash, entry, what); !sure) {
        return refuse(std::move(sure.error()));
    }

    const QByteArray aside = privateName();
    std::optional<OwnInfo> asideInfo;
    // Another entry can come to the name before the move, and it can be a doubtful one. So the
    // hidden name has an info file that tells that, until the look after the move.
    if (trash.info.isValid()) {
        auto copied = entry.info ? copyInfoUnsure(trash.info, entry.name, *entry.info, aside)
                                 : writeInfoUnsure(trash.info, aside, kNoOrigin);
        if (!copied) {
            const int error = copied.error().error;
            ActionProblem problem = error == ENOENT ? changedProblem(what) : removalProblem(trash, error, what);
            tellLeft(problem, copied.error().left);
            return std::unexpected(Refusal{std::move(problem), isNoSpace(error) ? Later::NeedsSpace : Later::No});
        }
        asideInfo = std::move(*copied);
    }
    const auto dropCopy = [&](ActionProblem* problem) {
        if (asideInfo && !removeInfo(trash.info, aside, std::move(*asideInfo)) && problem) {
            tellLeft(*problem, infoName(aside));
        }
    };
    // The entry can have its hidden name, and the info file stays with it.
    const auto tellInfo = [&](ActionProblem& problem) {
        if (asideInfo) {
            tellLeft(problem, infoName(aside));
        }
    };
    // Another entry can have come to the name before the move, and then that one is hidden now.
    const auto keepHidden = [&] {
        const auto hidden = freshNodeAt(trash.files.get(), aside);
        Removals::shared().keepHidden(hidden ? hidden->id : entry.id);
    };
    std::optional<Hiding> hiding(std::in_place, entry.name);
    if (const auto taken = takeName(trash, entry.name, aside); !taken) {
        // A disk can do it and report an error, or stop between the two names.
        ActionProblem problem = removalProblem(trash, taken.error(), what);
        const auto there = freshNodeAt(trash.files.get(), aside);
        const auto old = freshNodeAt(trash.files.get(), entry.name);
        if (!there && there.error() == ENOENT) {
            dropCopy(&problem);
            if (taken.error() == ENOENT && !old && old.error() == ENOENT) {
                return {};
            }
            return std::unexpected(
                Refusal{std::move(problem), isNoSpace(taken.error()) ? Later::NeedsSpace : Later::No});
        }
        const bool isMoved = there && (old ? old->id != there->id : old.error() == ENOENT);
        if (!isMoved) {
            keepHidden();
            tellPrivateName(problem, trash, aside);
            tellInfo(problem);
            return refuse(std::move(problem));
        }
    }

    // The entry can have gone and come again until here, also by an undo and a
    // new move of this program. It then has another info file at its name. From
    // here on, nothing finds it at its name.
    const auto after = look(trash, entry, aside);
    std::optional<ActionProblem> refusal;
    if (!after) {
        refusal = removalProblem(trash, after.error(), what);
    } else if (*after != Look::Same) {
        refusal = changedProblem(what);
    } else if (auto sure = checkSure(trash, entry, what); !sure) {
        // A disk can give the numbers of the entry and its info file to new ones.
        refusal = std::move(sure.error());
    }
    if (refusal) {
        const bool isGone = after && *after == Look::Gone;
        // The info file at the name was not touched, so only the entry goes back.
        if (isGone || moveSeen(trash.files.get(), aside, trash.files.get(), entry.name)) {
            dropCopy(&*refusal);
        } else {
            keepHidden();
            tellPrivateName(*refusal, trash, aside);
            tellInfo(*refusal);
        }
        return refuse(std::move(*refusal));
    }
    hiding.reset();
    if (entry.info && asideInfo) {
        confirmInfo(*asideInfo);
    } else {
        dropCopy(nullptr);
        asideInfo.reset();
    }
    const bool isInfoGone = !entry.info || removeInfo(trash.info, entry.name, *entry.info);
    const QByteArray leftInfo = isInfoGone ? QByteArray() : infoName(entry.name);

    const Node node{.id = entry.id, .mode = mode_t(entry.isFolder ? S_IFDIR : S_IFREG)};
    const auto removed = removeTree(trash.files, aside, node, [this, &request] {
        return shouldStop(request);
    });
    if (removed) {
        dropCopy(nullptr);
        std::ignore = Removals::shared().takePartial(entry.id);
        Removals::shared().forgetHidden(entry.id);
        return {};
    }
    const auto left = freshNodeAt(trash.files.get(), aside);
    const bool isGone = !left && left.error() == ENOENT;
    const RemovalFault fault = lookedAgain(removed.error(), left, entry.id);
    ActionProblem problem = faultProblem(trash, fault, isGone, what);
    if (isGone) {
        // Another program took it, or nobody can tell. Its origin stays, because that program can
        // need it.
        if (fault.isUnknown) {
            keepHidden();
        }
        tellPart(problem, removed.error(), entry.id);
        tellLeft(problem, leftInfo);
        tellInfo(problem);
        return refuse(std::move(problem));
    }
    tellPart(problem, removed.error(), entry.id);
    tellLeft(problem, leftInfo);
    const QByteArray name = giveNameBack(trash, aside, std::move(asideInfo), entry, problem);
    if (name != entry.name) {
        keepHidden(); // an undo does not find it at its name
    }
    if (name.isEmpty()) {
        tellPrivateName(problem, trash, aside);
    } else if (name != entry.name) {
        problem.leftAt = name;
        problem.reason += QLatin1String(". It has the name ") + quotedName(name) + QLatin1String(" now");
    }
    return refuse(std::move(problem));
}

TrashCleaner::Removed TrashCleaner::removeDirectly(const TrashFolder& trash, const TrashList::Entry& entry,
                                                   const CleanRequest& request) const
{
    const QString what = removalText(trash, entry.name);
    // Before the look, so that no undo takes the entry after it.
    if (!Removals::shared().begin(entry.id)) {
        return std::unexpected(Refusal{.problem = {}, .later = Later::HasUndo});
    }
    const auto end = qScopeGuard([&entry] {
        Removals::shared().end(entry.id);
    });
    const auto now = look(trash, entry, entry.name);
    if (!now || *now == Look::Changed) {
        return std::unexpected(Refusal{now ? changedProblem(what) : removalProblem(trash, now.error(), what)});
    }
    if (*now == Look::Gone) {
        return {};
    }
    // Again, because a disk can give the numbers of the entry and its info file to new ones.
    if (auto sure = checkSure(trash, entry, what); !sure) {
        return std::unexpected(Refusal{std::move(sure.error())});
    }
    const Node node{.id = entry.id, .mode = mode_t(entry.isFolder ? S_IFDIR : S_IFREG)};
    const auto removed = removeTree(trash.files, entry.name, node, [this, &request] {
        return shouldStop(request);
    });
    if (removed) {
        if (entry.info) {
            removeInfo(trash.info, entry.name, *entry.info);
        }
        std::ignore = Removals::shared().takePartial(entry.id);
        Removals::shared().forgetHidden(entry.id);
        return {};
    }
    const auto left = freshNodeAt(trash.files.get(), entry.name);
    const bool isGone = !left && left.error() == ENOENT;
    const RemovalFault fault = lookedAgain(removed.error(), left, entry.id);
    ActionProblem problem = faultProblem(trash, fault, isGone, what);
    if (fault.isUnknown) {
        Removals::shared().keepHidden(entry.id); // an undo must not say that it left the trash
    }
    tellPart(problem, removed.error(), entry.id);
    return std::unexpected(Refusal{std::move(problem)});
}

TrashCleaner::Removed TrashCleaner::lookAfterUndo(const TrashFolder& trash, const TrashList::Entry& entry,
                                                  const CleanRequest&) const
{
    const QString what = removalText(trash, entry.name);
    const auto now = look(trash, entry, entry.name);
    if (!now) {
        return std::unexpected(Refusal{removalProblem(trash, now.error(), what)});
    }
    switch (*now) {
    case Look::Gone:
        return {}; // it is back at its old place
    case Look::Changed:
        // After the undo, the user can move the same file to the trash again.
        if (const auto node = freshNodeAt(trash.files.get(), entry.name); !node || node->id != entry.id) {
            return std::unexpected(Refusal{changedProblem(what)});
        }
        break;
    case Look::Same:
        break;
    }
    return std::unexpected(Refusal{
        ActionProblem{.error = FileActionError::UsedByUndo,
                      .reason = what + QLatin1String(". It stays, because an undo worked on it at that moment")}});
}

} // namespace PhosphorServiceFiles
