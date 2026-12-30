// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "entrytransfer.h"

#include "clockwait.h"
#include "folderplace.h"
#include "moveplaces.h"
#include "nametext.h"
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
    EntryTransfer(const TransferPlan& plan, const TransferCalls& calls)
        : m_plan(plan)
        , m_source(plan.source)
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
        // Another program can have taken it away.
        if (!moveKnown(m_plan.target.folder.get(), name, m_source.folder.get(), m_source.name, now->id)) {
            const auto left = freshNodeAt(m_plan.target.folder.get(), name);
            if (left || left.error() != ENOENT) {
                m_wrongText = QLatin1String(left ? ". The other one is in the new folder, with the name "
                                                 : ". The other one can be in the new folder, with the name ")
                    + quotedName(name);
            }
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
                copied->problems.push_back(std::move(removed.error()));
                copied->isFinal = true;
            } else if (!removed->isEmpty()) {
                copied->entry.left.append(*std::move(removed));
            }
        }
        return copied;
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
                       m_plan.isMove ? Durability::Synced : Durability::Cached);
        if (const auto made = work.make(); !made) {
            const CopyFault& fault = made.error();
            const bool isWrite = fault.kind == Kind::Target;
            return endCopy(work, fault, record, isWrite ? errorOf(fault.error) : FileActionError::NoError);
        }
        if (record) {
            record->isRead = work.hasRead(record->tree);
            // Another entry can have had the name just for the copy.
            if (!record->isRead && !isGiven(work.readId())) {
                return endCopy(work, CopyFault{Kind::Changed, 0, m_source.name}, record);
            }
        }
        auto named = work.takeName(m_plan.firstNumber, m_plan.lastNumber);
        return named ? Outcome(Transferred{std::move(*named)}) : endCopy(work, named.error(), record);
    }

    /// After a fault. A complete copy goes away only when the source is still there.
    /// `writeError` is the error of the disk when it did not take the last bytes of the copy.
    Outcome endCopy(EntryCopy& work, const CopyFault& fault, const SourceRecord* record,
                    FileActionError writeError = FileActionError::NoError)
    {
        std::expected<CopiedEntry, CopyFault> named = std::unexpected(fault);
        if (!work.unseenEntry()) {
            if (!work.isComplete() || work.isSourceAsRead()) {
                return dropCopy(work, failure(fault));
            }
            // Each free number is better than a hidden name.
            named = work.takeName(m_plan.firstNumber, kMaxNumber);
        }
        const bool isUnseen = !named && work.unseenEntry();
        if (isUnseen) {
            named = *work.unseenEntry();
        }
        if (!named && !work.isComplete()) {
            return dropCopy(work, failure(named.error())); // another program replaced it
        }
        TransferFailure result = failure(fault);
        if (m_plan.isMove) {
            // The copy can be the only one, so its name goes to the disk too.
            const auto synced = syncFolder(m_plan.target.folder);
            writeError = synced || writeError != FileActionError::NoError ? writeError : errorOf(synced.error());
        }
        // After the flush, which can take long.
        NewEntry made = lookAtNew(m_plan.target, named ? *named : work.hiddenEntry());
        if (isUnseen && made.isTaken() && work.isComplete()) {
            // The disk shows both names again, and the copy never had its name.
            if (work.isSourceAsRead()) {
                return dropCopy(work, failure(fault));
            }
            named = std::unexpected(fault);
            made = lookAtNew(m_plan.target, work.hiddenEntry());
        }
        const Original original = lookForOriginal(m_source.folder, m_source.name, {m_entry, m_opened});
        const bool isOldThere = original == Original::There;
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
                + places.text;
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
        result.problem.reason =
            quotedName(m_source.name) + QLatin1String(" is copied, but the copy is not there") + places.text;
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
    const TransferCalls& m_calls;

    /// The source from before the copy.
    Descriptor m_entry;
    Node m_opened;
    /// The entry after its rename.
    Node m_node;
    QString m_wrongText;
    /// The name that the entry can have, when the disk refuses the look there.
    QByteArray m_unseenName;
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

std::expected<Transferred, TransferFailure> transferEntry(const TransferPlan& plan, const TransferCalls& calls)
{
    return EntryTransfer(plan, calls).run();
}

} // namespace PhosphorServiceFiles
