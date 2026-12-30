// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "entrytransfer.h"

#include "clockwait.h"
#include "folderplace.h"
#include "nametext.h"
#include "sourceremoval.h"
#include "treerecord.h"

#include <QElapsedTimer>

#include <cerrno>
#include <optional>
#include <utility>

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
    [[nodiscard]] TransferFailure failure(const CopyFault& fault) const
    {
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
        const auto moved = moveNoReplace(m_source.folder.get(), m_source.name, m_plan.target.folder.get(), name);
        if (!moved) {
            // The two folders can both be the reason of `ENOENT`.
            const int error = moved.error();
            const bool isGone = error == ENOENT && !nodeAt(m_source.folder.get(), m_source.name);
            return std::unexpected(CopyFault{isGone ? Kind::Source : Kind::Rename, error, m_source.name});
        }
        const auto now = freshNodeAt(m_plan.target.folder.get(), name);
        if (!now || now->id == m_plan.incoming.id) {
            m_node = now.value_or(m_plan.incoming);
            return {};
        }
        // Another program can have taken it away.
        if (!moveNoReplace(m_plan.target.folder.get(), name, m_source.folder.get(), m_source.name)
            && canBeThere(m_plan.target.folder.get(), name)) {
            m_wrongText = QLatin1String(". The other one is in the new folder, with the name ") + quotedName(name);
        }
        return std::unexpected(CopyFault{Kind::Changed, 0, m_source.name});
    }

    /// Empty when only a copy can do it.
    std::optional<Outcome> rename()
    {
        const NumberedName numbered = numberedName(m_plan.newName, S_ISDIR(m_plan.incoming.mode));
        CopyFault fault{Kind::Rename, EEXIST, m_source.name};
        for (int number = m_plan.firstNumber; number <= m_plan.lastNumber && isRenameFault(fault, EEXIST); ++number) {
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
            if (auto kept = removeSource(m_source, *before, m_plan.target, copied->entry,
                                         m_calls.progress.meter.shouldStop, m_calls.isEnding)) {
                copied->isNewThere = !kept->newName.isEmpty();
                copied->problems.push_back(std::move(*kept));
                copied->isFinal = true;
            }
        }
        return copied;
    }

    /// `record` is the source of a move, and learns if the copy read just that.
    Outcome copy(SourceRecord* record = nullptr)
    {
        EntryCopy work(m_source, m_plan.newName, m_plan.target, m_calls.progress,
                       m_plan.isMove ? Durability::Synced : Durability::Cached);
        if (const auto made = work.make(); !made) {
            return endCopy(work, made.error());
        }
        if (record) {
            record->isRead = work.hasRead(record->tree);
            // Another entry can have had the name just for the copy.
            if (!record->isRead && !isGiven(work.readId())) {
                return endCopy(work, CopyFault{Kind::Changed, 0, m_source.name});
            }
        }
        auto named = work.takeName(m_plan.firstNumber, m_plan.lastNumber);
        return named ? Outcome(Transferred{std::move(*named)}) : endCopy(work, named.error());
    }

    /// After a fault. A complete copy goes away only when the source is still there.
    Outcome endCopy(EntryCopy& work, const CopyFault& fault)
    {
        if (!work.isComplete() || work.isSourceAsRead()) {
            return dropCopy(work, failure(fault));
        }
        // Each free number is better than a hidden name.
        auto named = work.takeName(m_plan.firstNumber, kMaxNumber);
        if (!named && !work.isComplete()) {
            return dropCopy(work, failure(named.error())); // another program replaced it
        }
        const auto left = freshNodeAt(m_source.folder.get(), m_source.name);
        const bool isGone = !left && left.error() == ENOENT;
        TransferFailure result = failure(fault);
        if (named) {
            const FileOutcome outcome = isGone ? FileOutcome::OriginalGone : FileOutcome::BothStay;
            result.problem.outcome = outcome;
            result.problem.error = m_plan.isMove ? FileActionError::SourceKept : result.problem.error;
            // The file of the user has its name again, and the copy is of another one.
            const bool isBack = left && left->id == m_plan.incoming.id && !isGiven(work.readId());
            result.problem.reason = quotedName(m_source.name)
                + QLatin1String(isBack ? ": another program put its own file at the name, and that one was copied"
                                       : " is copied, but the old one is gone, changed or cannot be read")
                + outcomeText(outcome, false);
            result.problem.newName = named->name;
            return Transferred{.entry = std::move(*named),
                               .problems = {std::move(result.problem)},
                               .isFinal = m_plan.isMove};
        }
        if (named.error().kind == Kind::TargetMoved) {
            result.problem.targetFolder = whereIs(m_plan.target.folder);
        }
        // With only a hidden name, there is no new one for the user.
        result.problem.outcome = isGone ? FileOutcome::OriginalGone : FileOutcome::Unchanged;
        result.problem.reason +=
            QLatin1String(isGone ? ". The old one is gone, so the complete copy stays"
                                 : ". The old one is changed or cannot be read, so the complete copy stays");
        for (const QByteArray& name : work.hiddenNames()) {
            tellHidden(result.problem, name);
        }
        return std::unexpected(std::move(result));
    }

    [[nodiscard]] static Outcome dropCopy(EntryCopy& work, TransferFailure result)
    {
        for (const QByteArray& left : work.discard()) {
            tellHidden(result.problem, left);
        }
        return std::unexpected(std::move(result));
    }

    const TransferPlan& m_plan;
    const CopySource& m_source;
    const TransferCalls& m_calls;

    /// The entry after its rename.
    Node m_node;
    QString m_wrongText;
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
