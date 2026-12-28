// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "transferworker.h"

#include "actionfolder.h"
#include "actionids.h"
#include "copyfault.h"
#include "filefacts.h"
#include "nametext.h"
#include "sourcewalk.h"

#include <QFile>

#include <cerrno>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>

namespace PhosphorServiceFiles {

namespace {

/// The least time between two signals of the progress.
constexpr int kProgressMs = 100;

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

} // namespace

TransferWorker::TransferWorker(TransferRequest request, std::shared_ptr<const std::atomic<bool>> canceled,
                               std::shared_ptr<const std::atomic<bool>> stop)
    : m_request(std::move(request))
    , m_canceled(std::move(canceled))
    , m_stop(std::move(stop))
{
    m_result.id = m_request.id;
    m_result.action = m_request.action;
    m_progress.id = m_request.id;
}

bool TransferWorker::shouldStop() const
{
    return *m_canceled || *m_stop;
}

void TransferWorker::run()
{
    if (*m_canceled) {
        return;
    }
    if (const auto opened = openFolders(); !opened) {
        const ActionProblem& problem = opened.error();
        m_result.error = problem.error;
        m_result.reason = problem.reason;
        m_result.folderState = problem.folderState;
        Q_EMIT ended(m_result, {});
        return;
    }
    Q_EMIT progress(m_progress);
    m_sinceSignal.start();
    addEntries();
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
    m_targetPath = withoutSlashes(m_request.target.value_or(QFile::encodeName(m_request.folder)));
    auto target = m_request.target ? openTargetFolder(m_targetPath) : std::move(own);
    if (!target) {
        return std::unexpected(std::move(target.error()));
    }
    m_target = std::move(*target);
    const auto node = nodeOf(m_target.get());
    if (!node) {
        return std::unexpected(systemProblem(m_target, node.error(), QStringLiteral("Cannot read the target folder")));
    }
    m_targetNode = *node;
    return {};
}

void TransferWorker::addEntries()
{
    const QByteArray own = withoutSlashes(QFile::encodeName(m_request.folder));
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
        m_entries.push_back(std::move(entry));
    }
}

void TransferWorker::countAll()
{
    bool isKnown = true;
    for (Entry& entry : m_entries) {
        if (shouldStop()) {
            return;
        }
        isKnown = (entry.problem || count(entry)) && isKnown;
    }
    m_progress.isTotalKnown = isKnown;
    tellProgress();
}

/// Goes through the entry before the work. So what can never be copied fails
/// before the first file.
bool TransferWorker::count(Entry& entry)
{
    const auto folder = openHolder(entry.folder);
    if (!folder) {
        return false; // the copy tells it
    }
    SourceWalk walk(*folder, entry.name, m_targetNode.id);
    while (!shouldStop()) {
        const auto item = walk.next();
        if (!item) {
            const CopyFault& fault = item.error();
            if (fault.kind == CopyFault::Kind::Source && fault.error != EACCES && fault.error != EPERM) {
                return false; // a file can have gone just now, and the copy finds out
            }
            entry.problem = copyProblem(m_target, fault, entry.name);
            return true;
        }
        switch (item->step) {
        case SourceWalk::Step::Entry:
            if (S_ISREG(item->node.mode)) {
                entry.bytes += item->node.size;
                m_progress.bytesTotal += item->node.size;
            }
            [[fallthrough]];
        case SourceWalk::Step::Enter:
            ++entry.files;
            ++m_progress.entriesTotal;
            tellProgress();
            break;
        case SourceWalk::Step::Leave:
            break;
        case SourceWalk::Step::End:
            return true;
        }
    }
    return false;
}

void TransferWorker::goOn()
{
    while (m_next < m_entries.size() && !shouldStop()) {
        const Entry& entry = m_entries[m_next];
        const quint64 bytes = m_progress.bytesDone;
        const quint64 files = m_progress.entriesDone;
        if (copyNext(entry) == Outcome::Waits) {
            return;
        }
        const bool isCanceled =
            !m_result.failures.isEmpty() && m_result.failures.constLast().error == FileActionError::Canceled;
        if (isCanceled) {
            break;
        }
        // A file can have another size since the count, or the entry was skipped.
        m_progress.bytesDone = bytes + entry.bytes;
        m_progress.entriesDone = files + entry.files;
        ++m_next;
        if (!m_isForAll) {
            m_answer.reset();
        }
        tellProgress();
    }
    if (!*m_canceled) {
        end();
    }
}

TransferWorker::Outcome TransferWorker::copyNext(const Entry& entry)
{
    if (entry.problem) {
        fail(entry, *entry.problem);
        return Outcome::Done;
    }
    const auto refuse = [&](CopyFault::Kind kind, int error) {
        failCopy(entry, {{kind, error, entry.name}});
        return Outcome::Done;
    };
    // The user can move the folder away while a question waits, also to the trash.
    if (const auto placed = checkPlace({m_target, m_targetNode, m_targetPath}); !placed) {
        return refuse(placed.error().kind, placed.error().error);
    }
    const auto folder = openHolder(entry.folder);
    const auto holder = folder ? nodeOf(folder->get()) : std::unexpected(folder.error());
    const auto incoming = holder ? nodeAt(folder->get(), entry.name) : std::unexpected(holder.error());
    if (!incoming) {
        return refuse(CopyFault::Kind::Source, incoming.error());
    }
    const auto existing = nodeAt(m_target.get(), entry.name);
    if (!existing && existing.error() != ENOENT) {
        return refuse(CopyFault::Kind::Target, existing.error());
    }
    // A file onto itself is a second copy with a number, also when another path
    // or a second hard link leads to it.
    if (holder->id == m_targetNode.id || (existing && existing->id == incoming->id)) {
        copy(entry, *folder, 2);
        return Outcome::Done;
    }
    if (!existing) {
        copy(entry, *folder, 1);
        return Outcome::Done;
    }
    if (!m_answer) {
        ask(entry, *existing, *incoming);
        return Outcome::Waits;
    }
    switch (*m_answer) {
    case FileConflictAnswer::Skip:
        m_result.skipped.append(entry.given);
        break;
    case FileConflictAnswer::KeepBoth:
        copy(entry, *folder, 2);
        break;
    }
    return Outcome::Done;
}

void TransferWorker::copy(const Entry& entry, const Descriptor& folder, int first)
{
    const CopyProgress progress{
        .meter = {
            .shouldStop =
                [this] {
                    return shouldStop();
                },
            .onBytes =
                [this](quint64 bytes) {
                    m_progress.bytesDone += bytes;
                    tellProgress();
                },
        },
        .onEntry =
            [this, isFirst = true](const QByteArray& name) mutable {
                m_progress.entriesDone += isFirst ? 0 : 1;
                isFirst = false;
                m_progress.fileName = name;
                tellProgress();
            },
    };
    auto copied = copyEntry({folder, entry.name}, {m_target, m_targetNode, m_targetPath}, first, progress);
    if (copied) {
        m_result.fileNames.append(copied->name);
        for (const QByteArray& name : std::as_const(copied->left)) {
            m_notes.append(quotedName(copied->name) + QLatin1String(" is copied. The disk also keeps the hidden name ")
                           + quotedName(name));
        }
        m_copied.push_back(std::move(*copied));
        return;
    }
    failCopy(entry, copied.error());
}

void TransferWorker::failCopy(const Entry& entry, const CopyFailure& failure)
{
    ActionProblem problem = copyProblem(m_target, failure.fault, entry.name);
    if (stopsEachCopy(failure.fault, problem)) {
        failOthers(problem);
    }
    for (const QByteArray& name : failure.left) {
        problem.reason +=
            QLatin1String(". An entry with the hidden name ") + quotedName(name) + QLatin1String(" stays");
    }
    fail(entry, std::move(problem));
}

/// Each later entry would have the same fault.
void TransferWorker::failOthers(const ActionProblem& problem)
{
    for (std::size_t i = m_next + 1; i < m_entries.size(); ++i) {
        Entry& entry = m_entries[i];
        if (!entry.problem) {
            entry.problem = problem;
            entry.problem->reason =
                quotedName(entry.name) + QLatin1String(" is not copied, because the copy ended before it");
        }
    }
}

void TransferWorker::fail(const Entry& entry, ActionProblem problem)
{
    if (m_result.failures.isEmpty()) {
        m_result.nameError = problem.nameError;
        m_result.folderState = problem.folderState;
    }
    m_result.failures.append({entry.given, problem.error, std::move(problem.reason)});
}

quint64 TransferWorker::countTaken() const
{
    quint64 count = 0;
    for (std::size_t i = m_next + 1; i < m_entries.size(); ++i) {
        count += !m_entries[i].problem && nodeAt(m_target.get(), m_entries[i].name) ? 1 : 0;
    }
    return count;
}

void TransferWorker::ask(const Entry& entry, const Node& existing, const Node& incoming)
{
    FileConflict question;
    question.id = m_request.id;
    question.question = nextActionId();
    question.fileName = entry.name;
    question.label = displayText(decodeUtf8(entry.name));
    question.existing = factsOf(m_targetPath, entry.name, existing);
    question.incoming = factsOf(entry.folder, entry.name, incoming);
    question.existing.isNewer = existing.modified > incoming.modified;
    question.incoming.isNewer = incoming.modified > existing.modified;
    question.others = countTaken();
    m_question = question.question;
    Q_EMIT conflict(question);
}

void TransferWorker::answer(quint64 question, FileConflictAnswer answer, bool forAll)
{
    if (*m_canceled || m_question == 0 || question != m_question) {
        return;
    }
    m_question = 0;
    m_answer = answer;
    m_isForAll = forAll;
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
        const bool isTold =
            !m_result.failures.isEmpty() && m_result.failures.constLast().error == FileActionError::Canceled;
        if (!isTold) {
            const Entry& entry = m_entries[m_next];
            fail(entry, copyProblem(m_target, {.kind = CopyFault::Kind::Canceled}, entry.name));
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
    if (!m_copied.empty()) {
        step = {m_request.action, m_request.folder, Copies{m_targetPath, std::move(m_copied)}};
    }
    m_target = Descriptor();
    Q_EMIT ended(m_result, step);
}

void TransferWorker::tellProgress(bool isLast)
{
    if (isLast || m_sinceSignal.hasExpired(kProgressMs)) {
        m_progress.label = displayText(decodeUtf8(m_progress.fileName));
        Q_EMIT progress(m_progress);
        m_sinceSignal.start();
    }
}

} // namespace PhosphorServiceFiles
