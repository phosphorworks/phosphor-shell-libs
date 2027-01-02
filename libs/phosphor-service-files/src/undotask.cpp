// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "undotask.h"

#include "actionfolder.h"
#include "copyfault.h"
#include "nametext.h"
#include "transferundo.h"
#include "trashmove.h"

#include <QFile>

#include <algorithm>
#include <cerrno>
#include <utility>

#include <fcntl.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

UndoTask::UndoTask(quint64 id, FileAction action, Transfers transfers, TrashEnvironment trash, TransferStop stop)
    : TransferTask(id, std::move(stop))
    , m_transfers(std::move(transfers))
    , m_trash(std::move(trash))
{
    m_result.id = id;
    m_result.action = action;
    m_result.isUndo = true;
    m_result.count = quint64(m_transfers.entries.size());
    m_result.undoFolder = m_transfers.folder;
    for (const TransferredEntry& entry : m_transfers.entries) {
        m_result.undoNames.append(entry.entry.name);
    }
}

std::expected<Descriptor, ActionProblem> UndoTask::openOwnFolder() const
{
    auto folder = openTargetFolder(m_transfers.folder);
    if (!folder || !m_transfers.folderId) {
        return folder;
    }
    const QString what = QLatin1String("The undo changes nothing in ") + quotedName(m_transfers.folder);
    const auto node = nodeOf(folder->get());
    if (!node) {
        return std::unexpected(systemProblem(*folder, node.error(), what));
    }
    if (node->id != *m_transfers.folderId) {
        return std::unexpected(ActionProblem{.error = FileActionError::ChangedSince,
                                             .reason = what + QLatin1String(", because it is another folder now")});
    }
    return folder;
}

void UndoTask::run()
{
    if (isEnding()) {
        return;
    }
    // All marks first. The rest can take long on a slow disk, and an `emptyTrash()` can run then.
    for (TransferredEntry& done : m_transfers.entries) {
        Entry entry{std::move(done)};
        if (entry.done.replaced) {
            entry.mark = std::make_unique<UndoMark>(entry.done.replaced->id);
        }
        m_entries.push_back(std::move(entry));
    }
    auto folder = openOwnFolder();
    if (!folder) {
        const ActionProblem& problem = folder.error();
        m_result.error = problem.error;
        m_result.reason = problem.reason;
        m_result.folderState = problem.folderState;
        // No undo step stays, so this is the last word about the old entries.
        for (const Entry& entry : m_entries) {
            if (entry.done.replaced) {
                ActionProblem kept{.error = problem.error, .reason = problem.reason};
                tellInTrash(kept, replacedText(), *entry.done.replaced);
                m_result.failures.append(failureOf(entry.done.entry.name, std::move(kept)));
            }
        }
        m_entries.clear();
        Q_EMIT ended(m_result, {});
        return;
    }
    m_folder = std::move(*folder);
    beginProgress();
    // Each old folder is open only during the count and the turn of its entry. The
    // program can have only some open files, and an undo can have many entries.
    bool isKnown = true;
    for (Entry& entry : m_entries) {
        if (!shouldStop()) {
            countFirst(entry);
        }
        isKnown = isKnown && entry.load && entry.load->isKnown;
    }
    // The last entry first, because it can have replaced an earlier one, or it can be
    // the old folder of an earlier one.
    std::ranges::reverse(m_entries);
    m_progress.isTotalKnown = isKnown;
    tellProgress();
    for (Entry& entry : m_entries) {
        if (shouldStop()) {
            break;
        }
        const FileTransferProgress before = m_progress;
        undo(entry);
        if (!m_result.failures.isEmpty() && m_result.failures.constLast().error == FileActionError::Canceled) {
            end(true);
            return;
        }
        setDone(before, entry.load.value_or(Load{}));
        ++m_countDone;
        tellProgress();
    }
    end(m_countDone < m_entries.size());
}

void UndoTask::countFirst(Entry& entry)
{
    if (!entry.done.from) {
        entry.load = countRename();
        return;
    }
    const auto to = openTargetFolder(entry.done.from->folder);
    const auto toNode = to ? nodeOf(to->get()) : std::unexpected(0);
    const auto here = nodeOf(m_folder.get());
    if (toNode && here) {
        entry.isRename = isOnMount(*toNode, *here);
        entry.load = entry.isRename ? countRename() : count(m_folder, entry.done.entry.name, toNode->id);
    }
}

std::vector<ActionProblem> UndoTask::takeBack(Entry& entry)
{
    if (!entry.done.from) {
        auto problem = undoCopy(m_folder, entry.done.entry, m_trash);
        return problem ? std::vector{std::move(*problem)} : std::vector<ActionProblem>();
    }
    auto moved = moveBack(entry);
    if (!moved) {
        return {std::move(moved.error())};
    }
    m_notes += leftNotes(moved->entry);
    m_result.hiddenNames += moved->entry.left;
    return std::move(moved->problems);
}

std::expected<Transferred, ActionProblem> UndoTask::moveBack(Entry& entry)
{
    const CopiedEntry& moved = entry.done.entry;
    const MovedFrom& from = *entry.done.from;
    const QString what = QLatin1String("Cannot move ") + quotedName(moved.name) + QLatin1String(" back");
    const auto to = openTargetFolder(from.folder);
    if (!to) {
        ActionProblem problem = to.error();
        problem.targetFolder = TargetFolder::NotFound; // it was not open
        return std::unexpected(std::move(problem));
    }
    const auto toNode = nodeOf(to->get());
    if (!toNode) {
        ActionProblem problem = systemProblem(*to, toNode.error(), what);
        problem.targetFolder = placeAfter(*to, {CopyFault::Kind::PlaceUnknown, toNode.error()});
        return std::unexpected(std::move(problem));
    }
    const auto holder = nodeOf(m_folder.get());
    if (!holder) {
        return std::unexpected(systemProblem(m_folder, holder.error(), what));
    }
    const auto now = nodeAt(m_folder.get(), moved.name);
    if (!now) {
        return std::unexpected(systemProblem(m_folder, now.error(), what));
    }
    // Only the identity counts. The user can have changed the entry since then,
    // and its changes go with it.
    if (now->id != moved.node.id) {
        return std::unexpected(changedProblem(what));
    }
    if (nodeAt(to->get(), from.name)) {
        return std::unexpected(ActionProblem{.error = FileActionError::Exists,
                                             .reason = what + QLatin1String(": another entry has its old name")});
    }
    if (!entry.load) {
        entry.isRename = isOnMount(*toNode, *holder);
        entry.load = entry.isRename ? countRename() : count(m_folder, moved.name, toNode->id);
    }
    const CopySource source{m_folder, moved.name};
    const CopyTarget target{*to, *toNode, from.folder};
    const TransferPlan plan{.source = source,
                            .newName = from.name,
                            .holder = *holder,
                            .incoming = *now,
                            .target = target,
                            .isMove = true,
                            .firstNumber = 1,
                            .lastNumber = 1};
    const CopyProgress progress = copyProgress();
    const TransferCalls calls{
        .progress = progress,
        .beforeCopy = [&]() -> std::optional<ActionProblem> {
            // An earlier entry can have changed what the first count found.
            if (entry.isRename || !entry.load->isKnown || entry.load->fault) {
                entry.isRename = false;
                entry.load = countAgain(*entry.load, m_folder, moved.name, toNode->id);
            }
            if (entry.load->fault) {
                return copyProblem(*to, *entry.load->fault, moved.name, true);
            }
            return std::nullopt;
        },
        .isEnding =
            [this] {
                return isEnding();
            },
        .stillClocks = m_stillClocks,
    };
    TrashMove trash(*to, m_trash); // a move back replaces nothing
    auto done = transferEntry(plan, trash, calls);
    if (!done) {
        return std::unexpected(std::move(done.error().problem));
    }
    return std::move(*done);
}

bool UndoTask::isAllBack(const TransferredEntry& entry, const ActionProblem& problem) const
{
    if (!entry.from || problem.error != FileActionError::SourceKept || problem.outcome != FileOutcome::OriginalGone
        || !problem.isNewComplete || problem.newName != entry.from->name
        || problem.writeError != FileActionError::NoError || problem.targetFolder != TargetFolder::AtItsPlace) {
        return false;
    }
    // The other one can be there with a hidden name.
    return problem.leftAt.isEmpty() && problem.hiddenNames.isEmpty() && !problem.canOriginalBeThere
        && isOtherGone(entry);
}

bool UndoTask::isOtherGone(const TransferredEntry& entry) const
{
    const auto other = freshNodeAt(m_folder.get(), entry.entry.name);
    return !other && other.error() == ENOENT;
}

FileActionFailure UndoTask::failureFor(const TransferredEntry& entry, ActionProblem problem) const
{
    FileActionFailure failure = failureOf(entry.entry.name, std::move(problem));
    if (entry.from) {
        failure.oldFolder = entry.from->folder;
        failure.oldName = entry.from->name;
        // The outcome is the same when the disk does not tell it.
        const bool isOtherUnknown = failure.outcome == FileOutcome::OriginalGone && !isOtherGone(entry);
        failure.canOriginalBeThere = failure.canOriginalBeThere || isOtherUnknown;
    }
    return failure;
}

bool UndoTask::canComeBack(Entry& entry)
{
    const TrashedEntry& replaced = *entry.done.replaced;
    if (!entry.mark->isSet()) {
        entry.mark = std::make_unique<UndoMark>(replaced.id); // the removal can have ended
    }
    // Without the mark, an `emptyTrash()` works on it.
    const InTrash found = entry.mark->isSet() ? findInTrash(replaced) : InTrash::Unknown;
    ActionProblem problem{.error = FileActionError::NotInTrash,
                          .reason = QLatin1String("The undo changes nothing for ") + quotedName(entry.done.entry.name)};
    if (found == InTrash::There) {
        // The look also finds it in a trash that brings nothing back, such as a link.
        const auto trash = openTrash(replaced.place, WhenMissing::Fail);
        const bool isLocked = trash && ::faccessat(trash->files.get(), ".", W_OK | X_OK, AT_EACCESS) != 0;
        const int error = errno;
        if (trash && !isLocked) {
            return true;
        }
        problem.reason += QLatin1String(". ")
            + (isLocked ? quotedName(replaced.place.path()) + QLatin1String(" cannot be a trash: ") + errorText(error)
                        : trash.error().reason);
    }
    tellInTrash(problem, replacedText(), replaced, found);
    m_result.failures.append(failureFor(entry.done, std::move(problem)));
    return false;
}

void UndoTask::undo(Entry& entry)
{
    const QByteArray name = entry.done.entry.name;
    const std::optional<TrashedEntry>& replaced = entry.done.replaced;
    // The new entry goes only when the old one can come back. Else the name would be empty.
    if (replaced && !canComeBack(entry)) {
        return;
    }
    auto problems = takeBack(entry);
    std::erase_if(problems, [&](const ActionProblem& problem) {
        if (!isAllBack(entry.done, problem)) {
            return false;
        }
        m_notes.append(problem.reason);
        return true;
    });
    // After a cancel, the next undo can bring it back.
    if (replaced && !problems.empty() && problems.back().error != FileActionError::Canceled) {
        tellInTrash(problems.back(), replacedText(), *replaced);
    }
    for (ActionProblem& problem : problems) {
        if (m_result.failures.isEmpty()) {
            m_result.nameError = problem.nameError;
            m_result.folderState = problem.folderState;
        }
        m_result.hiddenNames += problem.hiddenNames;
        m_result.failures.append(failureFor(entry.done, std::move(problem)));
    }
    if (!problems.empty()) {
        return;
    }
    m_result.fileNames.append(name);
    if (!replaced) {
        return;
    }
    BroughtBack back = bringBack(m_folder, *replaced);
    if (!back.failure) {
        return;
    }
    if (entry.done.from) {
        back.failure->newName = entry.done.from->name;
        back.failure->oldFolder = entry.done.from->folder;
        back.failure->oldName = entry.done.from->name;
    }
    // The new entry went back as a whole.
    back.failure->outcome = FileOutcome::OriginalGone;
    back.failure->isNewComplete = entry.done.from.has_value();
    // The result also has the new entry, so the place of the old one has its own values.
    back.failure->replacedAt = std::move(back.trashPath);
    back.failure->replacedState = back.state;
    back.failure->isInTrash = false;
    if (back.isOldGone) {
        back.failure->error = FileActionError::NotInTrash;
    }
    m_result.failures.append(std::move(*back.failure));
}

UndoStep UndoTask::rest()
{
    Transfers left{m_transfers.folder, {}, m_transfers.folderId};
    for (std::size_t i = m_entries.size(); i > m_countDone; --i) {
        left.entries.push_back(std::move(m_entries[i - 1].done));
    }
    return {m_result.action, QFile::decodeName(m_transfers.folder), std::move(left)};
}

void UndoTask::end(bool isCanceled)
{
    UndoStep step;
    // As the call had them.
    std::ranges::reverse(m_result.fileNames);
    if (isCanceled) {
        const bool isTold =
            !m_result.failures.isEmpty() && m_result.failures.constLast().error == FileActionError::Canceled;
        if (!isTold) {
            const TransferredEntry& next = m_entries[m_countDone].done;
            m_result.failures.append(
                failureFor(next,
                           {.error = FileActionError::Canceled,
                            .reason = quotedName(next.entry.name) + QLatin1String(" stays, because of the cancel")}));
        }
        m_result.error = FileActionError::Canceled;
        m_result.reason =
            QStringLiteral("The undo was canceled. %1 of %2 entries are done").arg(m_countDone).arg(m_entries.size());
        step = rest();
    } else if (!m_result.failures.isEmpty()) {
        std::ranges::reverse(m_result.failures);
        m_result.error = m_result.failures.constFirst().error;
        m_result.reason = m_result.failures.constFirst().reason;
    }
    if (!m_result.reason.isEmpty()) {
        m_notes.prepend(m_result.reason);
    }
    m_result.reason = m_notes.join(QLatin1String(". "));
    tellProgress(true);
    m_entries.clear();
    m_folder = Descriptor();
    if (!isEnding()) {
        Q_EMIT ended(m_result, step);
    }
}

} // namespace PhosphorServiceFiles
