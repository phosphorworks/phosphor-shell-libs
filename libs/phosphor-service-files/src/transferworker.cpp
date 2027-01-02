// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "transferworker.h"

#include "actionfolder.h"
#include "actionids.h"
#include "copyfault.h"
#include "filefacts.h"
#include "folderplace.h"
#include "nametext.h"
#include "sourcewalk.h"
#include "trashgate.h"

#include <QFile>
#include <QHash>

#include <algorithm>
#include <cerrno>
#include <ranges>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>

namespace PhosphorServiceFiles {

namespace {

QByteArray withoutSlashes(QByteArray path)
{
    while (path.size() > 1 && path.endsWith('/')) {
        path.chop(1);
    }
    return path;
}

std::expected<Descriptor, int> openHolder(const QByteArray& path)
{
    Descriptor folder(::openat(AT_FDCWD, path.constData(), O_PATH | O_DIRECTORY | O_CLOEXEC));
    if (!folder.isValid()) {
        return std::unexpected(errno);
    }
    return folder;
}

bool isSame(const Node& one, const Node& other)
{
    return one.id == other.id && (one.mode & S_IFMT) == (other.mode & S_IFMT) && one.size == other.size
        && one.modified == other.modified;
}

} // namespace

TransferWorker::TransferWorker(TransferRequest request, TransferStop stop)
    : TransferTask(request.id, std::move(stop))
    , m_request(std::move(request))
    , m_ids(m_request.ids)
{
    m_result.id = m_request.id;
    m_result.action = m_request.action;
}

bool TransferWorker::isMove() const
{
    return m_request.action == FileAction::Move;
}

void TransferWorker::prepare()
{
    if (!std::exchange(m_isPrepared, true)) {
        addEntries();
        if (m_request.findsIds) {
            findIds();
        }
    }
}

void TransferWorker::run()
{
    if (isEnding()) {
        return;
    }
    prepare();
    if (const auto opened = openFolders(); !opened) {
        const ActionProblem& problem = opened.error();
        m_result.error = problem.error;
        m_result.reason = problem.reason;
        m_result.nameError = problem.nameError;
        m_result.folderState = problem.folderState;
        Q_EMIT ended(m_result, {});
        return;
    }
    beginProgress();
    countAll();
    goOn();
}

std::expected<void, ActionProblem> TransferWorker::openFolders()
{
    // The folder of the actions has its own rules, also when it is the source.
    auto own = openActionFolder(m_request.folder, m_request.home);
    if (!own) {
        return std::unexpected(std::move(own.error()));
    }
    if (m_request.icon) {
        auto held = openFolderIn(*own, m_request.icon->name, m_request.icon->id);
        if (!held) {
            return std::unexpected(std::move(held.error()));
        }
        m_target = std::move(held->folder);
        m_targetPath = std::move(held->path);
    } else {
        m_targetPath = withoutSlashes(m_request.target.value_or(QFile::encodeName(m_request.folder)));
        auto target = m_request.target ? openTargetFolder(m_targetPath) : std::move(own);
        if (!target) {
            return std::unexpected(std::move(target.error()));
        }
        m_target = std::move(*target);
    }
    const auto node = nodeOf(m_target.get());
    if (!node) {
        return std::unexpected(systemProblem(m_target, node.error(), QStringLiteral("Cannot read the target folder")));
    }
    m_targetNode = *node;
    return {};
}

CopyTarget TransferWorker::place() const
{
    return {m_target, m_targetNode, m_targetPath};
}

void TransferWorker::addEntries()
{
    const QByteArray own = withoutSlashes(QFile::encodeName(m_request.folder));
    QHash<QByteArray, std::size_t> folders;
    for (const QByteArray& given : m_request.entries) {
        Entry entry{given, own, given};
        if (m_request.arePaths) {
            const QByteArray path = withoutSlashes(given);
            const qsizetype slash = path.lastIndexOf('/');
            entry.folder = slash == 0 ? QByteArray("/") : path.first(qMax(qsizetype(0), slash));
            entry.name = path.sliced(slash + 1);
        }
        if (!entry.folder.startsWith('/') || entry.folder.contains('\0')) {
            entry.problem = nameProblem(FileNameError::Empty, given);
            entry.problem->reason = quotedName(given) + QLatin1String(" is not an absolute path");
        } else if (auto valid = checkEntryName(entry.name); !valid) {
            entry.problem = std::move(valid.error());
        }
        // The same folder can come again after another one.
        const auto known = folders.constFind(entry.folder);
        const std::size_t source = known != folders.cend() ? *known : m_sources.size();
        if (known == folders.cend()) {
            folders.insert(entry.folder, source);
            m_sources.push_back({entry.folder, {}});
        }
        m_sources[source].entries.push_back(m_entries.size());
        m_entries.push_back(std::move(entry));
    }
}

/// An entry that is not there now has no id, so it fails at its turn.
void TransferWorker::findIds()
{
    m_ids.emplace();
    for (const SourceFolder& source : m_sources) {
        const auto folder = openHolder(source.folder);
        for (const std::size_t i : source.entries) {
            if (!folder || shouldStop()) {
                break;
            }
            const Entry& entry = m_entries[i];
            if (const auto node = entry.problem ? std::unexpected(0) : nodeAt(folder->get(), entry.name)) {
                m_ids->insert(entry.given, node->id);
            }
        }
    }
}

void TransferWorker::countAll()
{
    if (m_entries.size() > 1) {
        m_mounts.emplace(); // before the first look
    }
    bool isKnown = true;
    for (Entry& entry : m_entries) {
        if (shouldStop()) {
            return;
        }
        if (!entry.problem) {
            countEntry(entry);
            isKnown = isKnown && entry.load.isKnown;
        }
    }
    for (SourceFolder& source : m_sources) {
        const std::optional<SeenFolder> plainIn = m_entries[source.entries.front()].plainIn;
        const bool isSame = std::ranges::all_of(source.entries, [&](std::size_t i) {
            return m_entries[i].plainIn == plainIn;
        });
        source.plainIn = isSame ? plainIn : std::nullopt;
    }
    m_progress.isTotalKnown = isKnown;
    tellProgress();
}

/// Goes through the entry before the work. So what can never be copied fails
/// before the first file.
void TransferWorker::countEntry(Entry& entry)
{
    const auto folder = openHolder(entry.folder);
    const auto holder = folder ? nodeOf(folder->get()) : std::unexpected(folder.error());
    if (!holder) {
        entry.load.isKnown = false; // the work tells it
        return;
    }
    if (const auto node = nodeAt(folder->get(), entry.name)) {
        if (node->mount != 0 && node->mount == holder->mount) {
            entry.plainIn = SeenFolder{holder->id, holder->mount};
        }
        entry.problem = idProblem(entry, *node);
        if (entry.problem) {
            return;
        }
    }
    // Only the rename itself tells for sure. When it does not do, the count comes
    // before the copy.
    entry.isRename = isMove() && isOnMount(*holder, m_targetNode);
    entry.load = entry.isRename ? countRename() : count(*folder, entry.name, m_targetNode.id);
    entry.problem = problemOf(entry, entry.load.fault);
}

std::optional<ActionProblem> TransferWorker::problemOf(const Entry& entry, const std::optional<CopyFault>& fault) const
{
    return fault ? std::optional(copyProblem(m_target, *fault, entry.name, isMove())) : std::nullopt;
}

std::optional<ActionProblem> TransferWorker::idProblem(const Entry& entry, const Node& now) const
{
    return checkId(m_ids, entry.given, now, QLatin1String("Cannot move ") + quotedName(entry.name));
}

void TransferWorker::goOn()
{
    while (m_next < m_entries.size() && !shouldStop()) {
        Entry& entry = m_entries[m_next];
        const FileTransferProgress before = m_progress;
        if (next(entry) == Outcome::Waits) {
            setDone(before, {});
            return;
        }
        if (m_isStopped) {
            break;
        }
        setDone(before, entry.load);
        ++m_next;
        m_decision.seen.reset();
        if (!m_decision.isForAll) {
            m_decision.answer.reset();
        }
        // At once, because the next entry can take long. After the last one, the end tells it.
        tellProgress(m_progress.firstNewName != before.firstNewName && m_next < m_entries.size());
    }
    if (!isEnding()) {
        end();
    }
}

TransferWorker::Outcome TransferWorker::next(Entry& entry)
{
    if (entry.problem) {
        fail(entry, *entry.problem);
        return Outcome::Done;
    }
    // The user can move the folder away while a question waits, also to the trash.
    if (const auto placed = checkPlace(place()); !placed) {
        ActionProblem problem = copyProblem(m_target, placed.error(), entry.name, isMove());
        failOthers(problem);
        fail(entry, std::move(problem));
        return Outcome::Done;
    }
    const auto folder = openHolder(entry.folder);
    const auto holder = folder ? nodeOf(folder->get()) : std::unexpected(folder.error());
    const auto incoming = holder ? nodeAt(folder->get(), entry.name) : std::unexpected(holder.error());
    if (!incoming) {
        return refuse(entry, {CopyFault::Kind::Source, incoming.error(), entry.name});
    }
    // Again, because a copy or a question before it can take long.
    if (auto other = idProblem(entry, *incoming)) {
        fail(entry, std::move(*other));
        return Outcome::Done;
    }
    const auto existing = nodeAt(m_target.get(), entry.name);
    if (!existing && existing.error() != ENOENT) {
        // Some disks refuse a character in the look already.
        const auto kind = existing.error() == EINVAL ? CopyFault::Kind::NameRefused : CopyFault::Kind::Target;
        return refuse(entry, {kind, existing.error(), entry.name});
    }
    const Found found{*folder, *holder, *incoming, existing ? std::optional(*existing) : std::nullopt};
    const bool isInPlace = holder->id == m_targetNode.id;
    if (isMove() && isInPlace) {
        m_result.skipped.append(entry.given);
        return Outcome::Done;
    }
    if (isMove()) {
        // A move takes files away from there, so a test must own the folder.
        TrashGate::check(*folder);
    }
    if (const auto fault = findFault(found)) {
        return refuse(entry, *fault);
    }
    // An entry onto itself gets a number, also when another path or a second hard
    // link leads to it.
    if (isInPlace || (existing && existing->id == incoming->id)) {
        return transfer(entry, found, 2);
    }
    if (!existing) {
        return transfer(entry, found, 1);
    }
    if (!m_decision.answer) {
        ask(entry, found);
        return Outcome::Waits;
    }
    switch (*m_decision.answer) {
    case FileConflictAnswer::Skip:
        m_result.skipped.append(entry.given);
        break;
    case FileConflictAnswer::KeepBoth:
        return transfer(entry, found, 2);
    case FileConflictAnswer::Replace:
        return replace(entry, found);
    }
    return Outcome::Done;
}

std::optional<CopyFault> TransferWorker::findFault(const Found& found) const
{
    // The count of a copy finds this too. The kernel tells it only with an error
    // that has more than one meaning.
    if (isMove() && S_ISDIR(found.incoming.mode) && isInFolder(m_target, found.incoming.id).value_or(false)) {
        return CopyFault{CopyFault::Kind::IntoItself};
    }
    return std::nullopt;
}

TransferWorker::Outcome TransferWorker::replace(Entry& entry, const Found& found)
{
    // The answer was for the two entries that the user saw.
    const auto& seen = m_decision.seen;
    if (seen && !(isSame(seen->old, *found.existing) && isSame(seen->incoming, found.incoming))) {
        return askAgain(entry);
    }
    if (const auto fault = findNeed(entry, found)) {
        return refuse(entry, *fault);
    }
    const auto hasTrash = holdsTrash(m_target, entry.name, *found.existing, m_request.trash, [this] {
        return shouldStop();
    });
    if (!hasTrash || *hasTrash) {
        return refuse(entry, hasTrash ? CopyFault{CopyFault::Kind::TrashInReplaced, 0, entry.name} : hasTrash.error());
    }
    // Before the copy, which can take long.
    if (auto possible = checkReplace(entry); !possible) {
        fail(entry, std::move(possible.error()));
        return Outcome::Done;
    }
    const OldEntry old{entry.name, *found.existing};
    return transfer(entry, found, 1, &old);
}

std::optional<CopyFault> TransferWorker::findNeed(const Entry& entry, const Found& found)
{
    const Node& old = *found.existing;
    const auto isIn = [&](const Descriptor& folder, const Node& node) {
        const OpenFolder inner{&folder, node};
        return isInEntry(m_target, entry.name, old, {&inner, 1}, [this] {
            return shouldStop();
        });
    };
    const auto isInside = isIn(found.folder, found.holder);
    if (!isInside || *isInside) {
        return isInside ? CopyFault{CopyFault::Kind::InsideReplaced, 0, entry.name} : isInside.error();
    }
    // When the old entry is a mounted folder, a later entry with nothing mounted at it can be the same folder.
    const bool canBeAnywhere = old.mount != m_targetNode.mount || (m_mounts && m_mounts->haveChanged());
    // The first later entry that needs the old one, or the first one that nobody can tell about.
    std::size_t first = m_entries.size();
    std::optional<CopyFault> need;
    for (const SourceFolder& source : m_sources) {
        const auto begin = std::ranges::upper_bound(source.entries, m_next);
        const auto rest = std::ranges::subrange(begin, source.entries.end());
        const auto next = std::ranges::find_if(rest, [this](std::size_t i) {
            return !m_entries[i].problem;
        });
        if (next == rest.end() || *next > first) {
            continue;
        }
        const auto folder = openHolder(source.folder);
        const auto holder = folder ? nodeOf(folder->get()) : std::unexpected(folder.error());
        if (!holder) {
            continue; // its entries fail
        }
        const bool isTarget = holder->id == m_targetNode.id;
        const SeenFolder seen{holder->id, holder->mount};
        // Else a folder has a second place only when it is mounted there.
        const bool canHoldMounts = S_ISDIR(old.mode) && (canBeAnywhere || source.plainIn != seen);
        std::optional<std::expected<bool, CopyFault>> holds;
        for (const std::size_t i : std::ranges::subrange(next, rest.end())) {
            const bool isOutside = holds && *holds && !**holds;
            if (i > first || (isOutside && !isTarget && !canHoldMounts)) {
                break;
            }
            const Entry& later = m_entries[i];
            // Another hard link of an old file is an entry of its own.
            const bool canBeOld = isTarget || (canHoldMounts && (canBeAnywhere || later.plainIn != seen));
            if (later.problem || (isOutside && !canBeOld)) {
                continue;
            }
            const auto node = nodeAt(folder->get(), later.name);
            if (!node) {
                continue; // it fails
            }
            const bool isOld = canBeOld && node->id == old.id;
            if (!isOld && !holds) {
                holds = isIn(*folder, *holder);
            }
            if (isOld || !*holds || **holds) {
                first = i;
                need = isOld || *holds ? CopyFault{CopyFault::Kind::NeedsReplaced, 0, later.name} : holds->error();
                break;
            }
        }
    }
    return need;
}

TransferWorker::Outcome TransferWorker::transfer(Entry& entry, const Found& found, int firstNumber, const OldEntry* old)
{
    const CopySource source{found.folder, entry.name};
    const CopyTarget target = place();
    const TransferPlan plan{.source = source,
                            .newName = entry.name,
                            .holder = found.holder,
                            .incoming = found.incoming,
                            .target = target,
                            .isMove = isMove(),
                            .isGivenFile = m_ids.has_value(),
                            .firstNumber = firstNumber,
                            .old = old};
    const CopyProgress progress = copyProgress();
    const TransferCalls calls{
        .progress = progress,
        .beforeCopy =
            [&] {
                if (entry.isRename) {
                    entry.isRename = false;
                    entry.load = countAgain(entry.load, found.folder, entry.name, m_targetNode.id);
                }
                return problemOf(entry, entry.load.fault);
            },
        .isEnding =
            [this] {
                return isEnding();
            },
        .stillClocks = m_stillClocks,
    };
    TrashMove trash(m_target, m_request.trash);
    auto done = transferEntry(plan, trash, calls);
    if (done) {
        keep(entry, std::move(*done), old != nullptr);
        return Outcome::Done;
    }
    TransferFailure& failure = done.error();
    if (failure.asksAgain) {
        // The new entry can have left a hidden name, and the answer can be a cancel.
        noteLeft(failure.problem.hiddenNames);
        if (!failure.problem.leftText.isEmpty()) {
            m_notes.append(failure.problem.leftText);
        }
        return askAgain(entry);
    }
    if (failure.stopsEachCopy) {
        failOthers(failure.problem);
    }
    fail(entry, std::move(failure.problem));
    return Outcome::Done;
}

void TransferWorker::keep(const Entry& entry, Transferred done, bool isReplacement)
{
    if (done.isNewThere) {
        m_result.fileNames.append(done.entry.name);
        if (!isReplacement && m_progress.firstNewName.isEmpty()) {
            m_progress.firstNewName = done.entry.name;
        }
        m_notes += leftNotes(done.entry);
        m_result.hiddenNames += done.entry.left;
    } else {
        noteLeft(done.entry.left);
    }
    if (done.isOldGone) {
        m_notes.append(QLatin1String("The entry that ") + quotedName(done.entry.name)
                       + QLatin1String(" replaced is not in the trash any more"));
    }
    for (ActionProblem& problem : done.problems) {
        tell(entry, std::move(problem));
    }
    if (!done.isFinal) {
        m_done.push_back({std::move(done.entry),
                          isMove() && !done.isCopy ? std::optional(MovedFrom{entry.folder, entry.name}) : std::nullopt,
                          std::move(done.replaced)});
    }
}

TransferWorker::Outcome TransferWorker::refuse(const Entry& entry, const CopyFault& fault)
{
    fail(entry, copyProblem(m_target, fault, entry.name, isMove()));
    return Outcome::Done;
}

/// Each later copy would have the same fault. A rename needs no room on the
/// disk.
void TransferWorker::failOthers(const ActionProblem& problem)
{
    for (std::size_t i = m_next + 1; i < m_entries.size(); ++i) {
        Entry& entry = m_entries[i];
        if (!entry.problem && !(entry.isRename && problem.error == FileActionError::DiskFull)) {
            entry.problem.emplace();
            entry.problem->error = problem.error;
            entry.problem->nameError = problem.nameError;
            entry.problem->folderState = problem.folderState;
            entry.problem->targetFolder = problem.targetFolder;
            entry.problem->reason = quotedName(entry.name)
                + QLatin1String(isMove() ? " is not moved, because the move ended before it"
                                         : " is not copied, because the copy ended before it");
        }
    }
}

void TransferWorker::fail(const Entry& entry, ActionProblem problem)
{
    m_isStopped = m_isStopped || problem.error == FileActionError::Canceled;
    tell(entry, std::move(problem));
}

void TransferWorker::tell(const Entry& entry, ActionProblem problem)
{
    if (m_result.failures.isEmpty()) {
        m_result.nameError = problem.nameError;
        m_result.folderState = problem.folderState;
    }
    m_result.hiddenNames += problem.hiddenNames;
    m_result.failures.append(failureOf(entry.given, std::move(problem)));
}

quint64 TransferWorker::countTaken() const
{
    quint64 count = 0;
    for (std::size_t i = m_next + 1; i < m_entries.size(); ++i) {
        count += !m_entries[i].problem && nodeAt(m_target.get(), m_entries[i].name) ? 1 : 0;
    }
    return count;
}

void TransferWorker::ask(const Entry& entry, const Found& found)
{
    const Node& existing = *found.existing;
    FileConflict question;
    question.id = m_request.id;
    question.question = nextActionId();
    question.fileName = entry.name;
    question.label = displayText(decodeUtf8(entry.name));
    question.existing = factsOf(m_targetPath, entry.name, existing);
    question.incoming = factsOf(entry.folder, entry.name, found.incoming);
    question.existing.isNewer = existing.modified > found.incoming.modified;
    question.incoming.isNewer = found.incoming.modified > existing.modified;
    question.others = countTaken();
    question.canReplace = canReplace(entry);
    m_question = question.question;
    m_asked = {existing, found.incoming};
    Q_EMIT conflict(question);
}

TransferWorker::Outcome TransferWorker::askAgain(Entry& entry)
{
    m_decision = {};
    return next(entry);
}

std::expected<void, ActionProblem> TransferWorker::checkReplace(const Entry& entry) const
{
    if (!canTakeEntries(m_target, m_request.trash)) {
        return std::unexpected(copyProblem(m_target, {CopyFault::Kind::NoTrash, 0, entry.name}, entry.name, isMove()));
    }
    const auto safe = checkSafeRename(m_target);
    if (safe) {
        return {};
    }
    const RenameFault& fault = safe.error();
    const bool isUnknown = errorOf(fault.error) == FileActionError::NotSupported;
    ActionProblem problem = copyProblem(
        m_target, {isUnknown ? CopyFault::Kind::CannotPromise : CopyFault::Kind::Target, fault.error, entry.name},
        entry.name, isMove());
    problem.reason += QLatin1String(". Nothing changed");
    tellHidden(problem, fault.left);
    return std::unexpected(std::move(problem));
}

bool TransferWorker::canReplace(const Entry& entry)
{
    const auto possible = checkReplace(entry);
    if (possible) {
        return true;
    }
    noteLeft(possible.error().hiddenNames);
    // Each other fault can be over at the answer.
    const FileActionError error = possible.error().error;
    return error != FileActionError::NoTrash && error != FileActionError::NotSupported;
}

void TransferWorker::noteLeft(const QByteArrayList& names)
{
    for (const QByteArray& name : names) {
        m_notes.append(QLatin1String("An entry with the hidden name ") + quotedName(name) + QLatin1String(" stays"));
    }
    m_result.hiddenNames += names;
}

void TransferWorker::answer(quint64 question, FileConflictAnswer answer, bool forAll)
{
    if (isEnding() || question == 0 || question != m_question) {
        return;
    }
    m_question = 0;
    // "Replace" is for the entries that the question showed. `replace()` compares both, and the
    // move to the trash compares the old one again.
    m_decision = {};
    m_decision.answer = answer;
    m_decision.isForAll = forAll;
    m_decision.seen = m_asked;
    goOn();
}

void TransferWorker::wake()
{
    if (m_question != 0 && shouldStop()) {
        m_question = 0;
        goOn();
    }
}

void TransferWorker::end()
{
    if (m_next < m_entries.size()) {
        if (!m_isStopped) {
            static_cast<void>(refuse(m_entries[m_next], {.kind = CopyFault::Kind::Canceled}));
        }
        m_result.error = FileActionError::Canceled;
        m_result.reason =
            QStringLiteral("The call was canceled. %1 of %2 entries are done").arg(m_next).arg(m_entries.size());
    } else if (!m_result.failures.isEmpty()) {
        m_result.error = m_result.failures.constFirst().error;
        m_result.reason = m_result.failures.constFirst().reason;
    }
    if (!m_result.reason.isEmpty()) {
        m_notes.prepend(m_result.reason);
    }
    m_result.reason = m_notes.join(QLatin1String(". "));
    m_result.count = quint64(m_result.fileNames.size());
    tellProgress(true);
    UndoStep step;
    if (!m_done.empty()) {
        const auto id = m_request.icon ? std::optional(m_targetNode.id) : std::nullopt;
        step = {m_request.action, m_request.folder, Transfers{m_targetPath, std::move(m_done), id}};
    }
    m_target = Descriptor();
    Q_EMIT ended(m_result, step);
}

} // namespace PhosphorServiceFiles
