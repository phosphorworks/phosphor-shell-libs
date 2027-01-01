// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "entrytransfer.h"

#include "clockwait.h"
#include "folderplace.h"
#include "moveplaces.h"
#include "nametext.h"
#include "sourceflush.h"
#include "sourceremoval.h"
#include "treerecord.h"

#include <QElapsedTimer>

#include <cerrno>
#include <optional>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>

namespace PhosphorServiceFiles {

namespace {

using Kind = CopyFault::Kind;
using Outcome = std::expected<Transferred, TransferFailure>;

/// How long the source is recorded again after each wait.
constexpr int kLongestRecordMs = 5000;

class EntryTransfer
{
public:
    EntryTransfer(const TransferPlan& plan, TrashMove& trash, const TransferCalls& calls)
        : m_plan(plan)
        , m_source(plan.source)
        , m_trash(trash)
        , m_calls(calls)
    {
    }

    Outcome run()
    {
        if (!m_plan.isMove) {
            return copy();
        }
        if (auto renamed = rename()) {
            return std::move(*renamed);
        }
        return moveToOtherDisk();
    }

private:
    [[nodiscard]] TransferFailure failure(CopyFault fault) const
    {
        // The read of a deleted entry can give another error.
        if (fault.kind == Kind::Source && !canBeThere(m_source.folder.get(), m_source.name)) {
            fault.error = ENOENT;
        } else if (fault.kind == Kind::Source && fault.error == ENOENT && !fault.path.isEmpty()
                   && fault.path != m_source.name) {
            // Only a file in the entry is gone. So the original is not missing, and a second try can work.
            fault.kind = Kind::Changed;
        }
        ActionProblem problem = copyProblem(m_plan.target.folder, fault, m_source.name, m_plan.isMove);
        const bool stopsEach = stopsEachCopy(fault, problem);
        return {std::move(problem), stopsEach};
    }
    /// The test of a rename failed.
    [[nodiscard]] TransferFailure failure(Kind kind, const RenameFault& fault) const
    {
        TransferFailure result = failure(CopyFault{kind, fault.error, m_source.name});
        tellHidden(result.problem, fault.left);
        return result;
    }

    /// The new entry did not get the name of the old one.
    [[nodiscard]] TransferFailure notReplaced(ReplaceFailure& replace)
    {
        TransferFailure result =
            replace.problem ? TransferFailure{std::move(*replace.problem)} : failure(replace.fault);
        if (replace.problem) {
            m_oldText = QLatin1String(". ") + result.problem.reason;
        }
        if (replace.notBack) {
            m_oldText = QLatin1String(". ") + replace.notBack->reason;
            result.problem.reason += m_oldText;
            result.problem.replacedAt = std::move(replace.notBack->replacedAt);
            result.problem.replacedState = replace.notBack->replacedState;
        }
        m_isOldBack = !replace.problem && !replace.notBack;
        // `replacedAt` tells it for the old entry.
        result.problem.canBeInTrash = false;
        result.asksAgain = replace.asksAgain;
        return result;
    }

    /// Gives the entry its name in place of the old one.
    template<typename GiveName>
    [[nodiscard]] std::expected<Replaced, ReplaceFailure> replaceOld(GiveName giveName)
    {
        return replaceEntry(m_plan.target, *m_plan.old, m_trash,
                            {.giveName = std::move(giveName), .shouldStop = m_calls.progress.meter.shouldStop});
    }

    [[nodiscard]] static Transferred finish(CopiedEntry entry, Replaced replaced)
    {
        Transferred done{std::move(entry)};
        done.isOldGone = !replaced.trashed;
        done.isFinal = done.isOldGone;
        done.replaced = std::move(replaced.trashed);
        return done;
    }

    // ── One disk ───────────────────────────────────────────────────────────

    /// Gives the entry its new place. When another entry had the name of the
    /// source at that moment, that one goes back.
    std::expected<void, CopyFault> moveTo(const QByteArray& name)
    {
        if (auto placed = checkPlace(m_plan.target); !placed) {
            return placed;
        }
        const auto moved =
            moveKnown(m_source.folder.get(), m_source.name, m_plan.target.folder.get(), name, m_plan.incoming.id);
        if (!moved) {
            return lookAfterFault(name, moved.error());
        }
        const auto now = freshNodeAt(m_plan.target.folder.get(), name);
        if (!now || now->id == m_plan.incoming.id) {
            m_node = now.value_or(m_plan.incoming);
            return {};
        }
        // It can be the source of another program, or a file that one saved here just
        // after the rename. Nothing tells which.
        if (moveKnown(m_plan.target.folder.get(), name, m_source.folder.get(), m_source.name, now->id)) {
            m_wrongText =
                QLatin1String(". The other one is in the old folder now, with the name ") + quotedName(m_source.name);
            return std::unexpected(CopyFault{Kind::Changed, 0, m_source.name});
        }
        // Another program can have taken it away.
        const auto left = freshNodeAt(m_plan.target.folder.get(), name);
        if (left || left.error() != ENOENT) {
            m_wrongText = QLatin1String(left ? ". The other one is in the new folder, with the name "
                                             : ". The other one can be in the new folder, with the name ")
                + quotedName(name);
        }
        return std::unexpected(CopyFault{Kind::Changed, 0, m_source.name});
    }

    /// The disk can have done the rename, also when the first looks after it failed.
    std::expected<void, CopyFault> lookAfterFault(const QByteArray& name, int error)
    {
        const auto old = freshNodeAt(m_source.folder.get(), m_source.name);
        // Another program can have saved a new file at the old name.
        const bool isOldGone = old ? old->id != m_plan.incoming.id : old.error() == ENOENT;
        // `EXDEV` comes before any change.
        if (error == EXDEV || (old && !isOldGone)) {
            return std::unexpected(CopyFault{Kind::Rename, error, m_source.name});
        }
        const auto there = freshNodeAt(m_plan.target.folder.get(), name);
        const bool isOwn = there && there->id == m_plan.incoming.id;
        if (isOwn && isOldGone) {
            m_node = *there;
            return {};
        }
        if (isOwn || (!there && there.error() != ENOENT)) {
            m_unseenName = name;
            m_wrongText = QLatin1String(isOldGone ? ". It has no old name any more. It can be" : ". It can be")
                + QLatin1String(" in the new folder, with the name ") + quotedName(name);
        } else if (there && !old && isOldGone) {
            // The disk can have moved the file that another program saved just before. With
            // `EEXIST`, the file there can be older than the move.
            m_wrongText =
                QLatin1String(error == EEXIST
                                  ? ". It has no old name any more. It can be in the new folder, with the name "
                                  : ". It has no old name any more, and another file is in the new folder,"
                                    " with the name ")
                + quotedName(name);
        }
        // The two folders can both be the reason of `ENOENT`.
        const bool isGone = error == ENOENT && !old && m_unseenName.isEmpty();
        return std::unexpected(CopyFault{isGone ? Kind::Source : Kind::Rename, error, m_source.name});
    }

    /// Empty when only a copy can do it.
    std::optional<Outcome> rename()
    {
        const NumberedName numbered = numberedName(m_plan.newName, S_ISDIR(m_plan.incoming.mode));
        CopyFault fault{Kind::Rename, EEXIST, m_source.name};
        for (int number = m_plan.firstNumber;
             number <= m_plan.lastNumber && isRenameFault(fault, EEXIST) && m_unseenName.isEmpty(); ++number) {
            const QByteArray name = numbered.withNumber(number);
            const auto moved = moveTo(name);
            if (moved) {
                return Transferred{{name, m_node}};
            }
            fault = moved.error();
            if (m_plan.old && isRenameFault(fault, EEXIST) && m_unseenName.isEmpty()) {
                return replaceByRename();
            }
        }
        if (isRenameFault(fault, EXDEV)) {
            return std::nullopt;
        }
        return notMoved(failure(fault));
    }

    [[nodiscard]] static bool isRenameFault(const CopyFault& fault, int error)
    {
        return fault.kind == Kind::Rename && fault.error == error;
    }

    [[nodiscard]] Outcome notMoved(TransferFailure result) const
    {
        result.problem.reason += m_wrongText;
        if (!m_unseenName.isEmpty()) {
            result.problem.outcome = FileOutcome::OriginalGone;
            result.problem.canOriginalBeThere = true;
            result.problem.newName = m_unseenName;
            result.problem.targetFolder = placeOf(m_plan.target);
        }
        return std::unexpected(std::move(result));
    }

    std::optional<Outcome> replaceByRename()
    {
        // Before the old entry moves. One that goes and comes back has another time
        // of its last change, and then nobody can tell that it is the same.
        if (const auto possible = checkRenameBetween(m_source.folder, m_plan.target.folder); !possible) {
            if (possible.error().error == EXDEV) {
                return std::nullopt;
            }
            return notMoved(failure(Kind::Rename, possible.error()));
        }
        auto replaced = replaceOld([this] {
            return moveTo(m_plan.old->name);
        });
        if (replaced) {
            return finish({m_plan.old->name, m_node}, std::move(*replaced));
        }
        TransferFailure result = notReplaced(replaced.error());
        if (m_isOldBack && !m_unseenName.isEmpty()) {
            // The old entry has the name, so the new one did not get it.
            m_unseenName.clear();
            m_wrongText.clear();
        }
        return notMoved(std::move(result));
    }

    // ── Copy ───────────────────────────────────────────────────────────────

    /// A change during the wait is no reason to keep the source, so the record comes again
    /// after it.
    std::expected<SourceRecord, TransferFailure> recordSource()
    {
        const auto& shouldStop = m_calls.progress.meter.shouldStop;
        QElapsedTimer timer;
        timer.start();
        std::optional<SourceRecord> last;
        for (;;) {
            auto record = recordTree(m_source.folder, m_source.name, SourceWalk::Specials::Refuse, shouldStop);
            if (!record) {
                return std::unexpected(failure(record.error()));
            }
            // A program that saves all the time ends this too. The comparison before the
            // removal then sees its change.
            if (last && (*record == last->tree || timer.hasExpired(kLongestRecordMs))) {
                return *std::move(last);
            }
            const auto wait = waitForLaterTimes(m_source.folder, *record, m_calls.stillClocks, shouldStop);
            if (!wait) {
                return std::unexpected(failure(Kind::Removal, wait.error()));
            }
            if (!wait->isLater || !wait->hasPaused) {
                return SourceRecord{std::move(*record), *wait};
            }
            last = SourceRecord{std::move(*record), *wait};
        }
    }

    /// Only a call that knows its file asks for this one.
    [[nodiscard]] bool isGiven(const NodeId& id) const
    {
        return !m_plan.isGivenFile || id == m_plan.incoming.id;
    }

    Outcome moveToOtherDisk()
    {
        if (auto problem = m_calls.beforeCopy()) {
            return std::unexpected(TransferFailure{std::move(*problem)});
        }
        // Before the copy, so that no change of the source is unseen. After a stop, the copy
        // ends at its start.
        auto before = recordSource();
        if (!before) {
            return std::unexpected(before.error());
        }
        // The record is of what had the name at that moment.
        if (!isGiven(before->tree.top())) {
            return std::unexpected(failure(CopyFault{Kind::Changed, 0, m_source.name}));
        }
        Outcome copied = copy(&*before);
        if (copied && copied->problems.empty()) {
            auto removed = removeSource(m_source, *before, {m_entry, m_opened}, m_plan.target, copied->entry,
                                        m_calls.progress.meter.shouldStop, m_calls.isEnding);
            if (!removed) {
                copied->isNewThere = !removed.error().newName.isEmpty();
                addKept(*copied, std::move(removed.error()));
            } else if (!removed->isEmpty()) {
                copied->entry.left.append(*std::move(removed));
            }
        }
        return copied;
    }

    /// The source, or a part of it, stays after its copy got the name.
    static void addKept(Transferred& copied, ActionProblem kept)
    {
        // Nothing of the source went, so this is the same as a complete copy.
        copied.isCopy = kept.outcome == FileOutcome::BothStay && copied.replaced;
        copied.isFinal = !copied.isCopy;
        if (copied.isFinal && copied.replaced) {
            tellInTrash(kept, replacedText(), *copied.replaced);
        }
        copied.problems.push_back(std::move(kept));
    }

    /// The copy goes to its disk before another entry goes.
    [[nodiscard]] bool isDurable() const
    {
        return m_plan.isMove || m_plan.old;
    }

    /// `record` is the source of a move, and learns if the copy read just that.
    Outcome copy(SourceRecord* record = nullptr)
    {
        // Later, it tells if a source with no name is deleted or has another place.
        m_entry =
            Descriptor(::openat(m_source.folder.get(), m_source.name.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
        m_opened = nodeOf(m_entry.get()).value_or(Node{});
        if (record ? !record->tree.has(m_opened) : m_opened.id != m_plan.incoming.id) {
            m_entry = Descriptor(); // another program replaced it just now
        }
        EntryCopy work(m_source, m_plan.newName, m_plan.target, m_calls.progress,
                       isDurable() ? Durability::Synced : Durability::Cached);
        if (const auto made = work.make(); !made) {
            const CopyFault& fault = made.error();
            const bool isWrite = fault.kind == Kind::Target;
            return endCopy(work, failure(fault), record, isWrite ? errorOf(fault.error) : FileActionError::NoError);
        }
        if (record) {
            record->isRead = work.hasRead(record->tree);
            // Another entry can have had the name just for the copy.
            if (!record->isRead && !isGiven(work.readId())) {
                return endCopy(work, failure(CopyFault{Kind::Changed, 0, m_source.name}), record);
            }
        }
        if (m_plan.old) {
            return replaceByCopy(work, record);
        }
        auto named = work.takeName(m_plan.firstNumber, m_plan.lastNumber);
        return named ? Outcome(Transferred{std::move(*named)}) : endCopy(work, failure(named.error()), record);
    }

    Outcome replaceByCopy(EntryCopy& work, const SourceRecord* record)
    {
        // The name would come with a second hard link, and the removal of the old name could
        // then remove the file of another program.
        if (!work.hasSafeRename()) {
            return endCopy(work, failure({Kind::CannotPromise, 0, m_source.name}), record);
        }
        CopiedEntry entry;
        auto replaced = replaceOld([&]() -> std::expected<void, CopyFault> {
            auto named = work.takeExactName(m_plan.old->name);
            if (!named) {
                return std::unexpected(std::move(named.error()));
            }
            entry = std::move(*named);
            return {};
        });
        return replaced ? Outcome(finish(std::move(entry), std::move(*replaced)))
                        : endCopy(work, notReplaced(replaced.error()), record);
    }

    /// After a fault. A complete copy goes away only when the source is still there. That is
    /// so too when it did not replace the old entry, and before a question comes again.
    /// `writeError` is the error of the disk when it did not take the last bytes of the copy.
    Outcome endCopy(EntryCopy& work, TransferFailure result, const SourceRecord* record,
                    FileActionError writeError = FileActionError::NoError)
    {
        // When the old entry has its name again, the copy does not have it.
        const auto unseen = m_isOldBack ? std::nullopt : work.unseenEntry();
        std::expected<CopiedEntry, CopyFault> named = std::unexpected(CopyFault{});
        if (!unseen) {
            if (!work.isComplete() || work.isSourceAsRead()) {
                return dropCopy(work, std::move(result));
            }
            // Each free number is better than a hidden name.
            named = work.takeName(m_plan.firstNumber, kMaxNumber);
        }
        const bool isUnseen = !named && unseen;
        if (isUnseen) {
            named = *unseen;
        }
        if (!named && !work.isComplete()) {
            // Another program replaced it. The old entry can have a new place already.
            return dropCopy(work, m_plan.old ? std::move(result) : failure(named.error()));
        }
        result.asksAgain = false;
        if (isDurable()) {
            // The copy can be the only one, so its name goes to the disk too.
            const auto synced = syncFolder(m_plan.target.folder);
            writeError = synced || writeError != FileActionError::NoError ? writeError : errorOf(synced.error());
        }
        const auto lookAtOriginal = [&] {
            const OpenEntry opened{m_entry, m_opened};
            return record ? lookForParts(m_source.folder, m_source.name, opened, record->tree, m_calls.isEnding)
                          : lookForOriginal(m_source.folder, m_source.name, opened);
        };
        Original original = lookAtOriginal();
        // After the flush and the look at each part of the original, which can take long.
        NewEntry made = lookAtNew(m_plan.target, named ? *named : work.hiddenEntry());
        if (isUnseen && made.isTaken() && work.isComplete()) {
            // The disk shows both names again, and the copy never had its name.
            if (work.isSourceAsRead()) {
                return dropCopy(work, std::move(result));
            }
            // That look can take long too.
            original = lookAtOriginal();
            named = std::unexpected(CopyFault{});
            made = lookAtNew(m_plan.target, work.hiddenEntry());
        }
        const bool isOldThere = original == Original::There || original == Original::Partial;
        const bool hasAll = record && work.hasRead(record->tree) && writeError == FileActionError::NoError;
        const MovePlaces places = placesOf(made, original, hasAll);
        if (made.isTaken()) {
            return notThere(std::move(result), places, named ? named->left : work.hiddenNames());
        }
        result.problem.writeError = writeError;
        result.problem.isNewComplete = places.isNewComplete;
        result.problem.canOriginalBeThere = places.canOriginalBeThere;
        if (named) {
            result.problem.outcome = places.outcome;
            result.problem.error = m_plan.isMove ? FileActionError::SourceKept : result.problem.error;
            // The file of the user has its name again, and the copy is of another one.
            const auto left = freshNodeAt(m_source.folder.get(), m_source.name);
            const bool isBack = left && left->id == m_plan.incoming.id && !isGiven(work.readId());
            result.problem.reason = quotedName(m_source.name)
                + QLatin1String(isBack ? ": another program put its own file at the name, and that one was copied"
                                    : isUnseen && isOldThere
                                    ? " is copied, but the disk reported an error for the new name"
                                    : " is copied, but the old one is gone, changed or cannot be read")
                + places.text + m_oldText;
            if (writeError != FileActionError::NoError) {
                result.problem.reason += QLatin1String(". The disk did not confirm the new one");
            }
            result.problem.newName = named->name;
            result.problem.targetFolder = placeOf(m_plan.target);
            return Transferred{.entry = std::move(*named),
                               .problems = {std::move(result.problem)},
                               .isFinal = m_plan.isMove};
        }
        result.problem.targetFolder = placeOf(m_plan.target);
        // With only a hidden name, there is no new one for the user.
        result.problem.outcome = isOldThere ? FileOutcome::Unchanged : FileOutcome::OriginalGone;
        result.problem.hasHiddenCopy = !isOldThere || (hasAll && made.state == NewEntry::State::There);
        result.problem.reason +=
            QLatin1String(isOldThere ? ". The old one is changed or cannot be read, so the complete copy stays"
                                     : ". The old one is gone or cannot be read, so the complete copy stays");
        for (const QByteArray& name : work.hiddenNames()) {
            tellHidden(result.problem, name);
        }
        return std::unexpected(std::move(result));
    }

    /// Another program took the complete copy away. A hidden name can still have it, so this
    /// removes nothing.
    [[nodiscard]] Outcome notThere(TransferFailure result, const MovePlaces& places, const QByteArrayList& left) const
    {
        result.problem.outcome = places.outcome;
        result.problem.canOriginalBeThere = places.canOriginalBeThere;
        if (places.outcome == FileOutcome::OriginalGone) {
            result.problem.error = FileActionError::SourceMissing;
        } else if (m_plan.isMove) {
            result.problem.error = FileActionError::SourceKept;
        }
        result.problem.reason = quotedName(m_source.name) + QLatin1String(" is copied, but the copy is not there")
            + places.text + m_oldText;
        result.problem.targetFolder = placeOf(m_plan.target);
        for (const QByteArray& name : left) {
            tellHidden(result.problem, name);
        }
        result.stopsEachCopy = false; // the error is not that of the disk any more
        return std::unexpected(std::move(result));
    }

    [[nodiscard]] Outcome dropCopy(EntryCopy& work, TransferFailure result) const
    {
        const QByteArrayList left = work.discard();
        for (const QByteArray& name : left) {
            tellHidden(result.problem, name);
        }
        if (!left.isEmpty()) {
            // The part goes with its folder, and another program can have moved that.
            result.problem.targetFolder = placeOf(m_plan.target);
        }
        // Without its handle, a source that has no name can have another place.
        const Original original =
            m_entry.isValid() ? lookForOriginal(m_source.folder, m_source.name, {m_entry, m_opened}) : Original::There;
        if (original != Original::There) {
            result.problem.outcome = FileOutcome::OriginalGone;
            result.problem.canOriginalBeThere = original == Original::Unknown;
            result.problem.reason += QLatin1String(". The old one is gone or cannot be read, and there is no new one");
            result.asksAgain = false;
            // The caller stops at a cancel.
            if (result.problem.error != FileActionError::Canceled) {
                result.problem.error = FileActionError::SourceMissing;
                result.stopsEachCopy = false;
            }
        }
        return std::unexpected(std::move(result));
    }

    const TransferPlan& m_plan;
    const CopySource& m_source;
    TrashMove& m_trash;
    const TransferCalls& m_calls;

    /// The source from before the copy.
    Descriptor m_entry;
    Node m_opened;
    /// The entry after its rename.
    Node m_node;
    QString m_wrongText;
    /// The name that the entry can have, when the disk refuses the look there.
    QByteArray m_unseenName;
    /// Why the old entry did not get its name again, and where it is.
    QString m_oldText;
    /// The old entry went and came back to its name.
    bool m_isOldBack = false;
};

} // namespace

QStringList leftNotes(const CopiedEntry& entry)
{
    QStringList notes;
    for (const QByteArray& name : entry.left) {
        notes.append(quotedName(entry.name) + QLatin1String(" is complete. The disk also keeps the hidden name ")
                     + quotedName(name));
    }
    return notes;
}

std::expected<Transferred, TransferFailure> transferEntry(const TransferPlan& plan, TrashMove& trash,
                                                          const TransferCalls& calls)
{
    return EntryTransfer(plan, trash, calls).run();
}

} // namespace PhosphorServiceFiles
