// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "newfiletask.h"

#include "actionfolder.h"
#include "entrymove.h"
#include "entrytransfer.h"
#include "filecopy.h"
#include "nametext.h"

#include <QFile>

#include <cerrno>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

using Kind = CopyFault::Kind;

/// The rights that the folder and the user give to a new file. A file with no name tells them, so
/// no content is ever in a file with these rights. On a disk with no such files, the new file is
/// only for the user.
mode_t newFileRights(const Descriptor& folder)
{
    const Descriptor file(::openat(folder.get(), ".", O_WRONLY | O_TMPFILE | O_CLOEXEC, 0666));
    const auto node = file.isValid() ? nodeOf(file.get()) : std::unexpected(errno);
    return node ? node->mode & 0666 : 0600;
}

} // namespace

NewFileTask::NewFileTask(TransferRequest request, QByteArray name, TransferStop stop)
    : TransferTask(request.id, std::move(stop))
    , m_request(std::move(request))
    , m_name(std::move(name))
    , m_path(QFile::encodeName(m_request.folder))
{
    m_result.id = m_request.id;
    m_result.action = m_request.action;
}

void NewFileTask::run()
{
    if (isEnding()) {
        return;
    }
    if (const auto opened = open(); !opened) {
        const ActionProblem& problem = opened.error();
        m_result.error = problem.error;
        m_result.reason = problem.reason;
        m_result.nameError = problem.nameError;
        m_result.folderState = problem.folderState;
        Q_EMIT ended(m_result, {});
        return;
    }
    beginProgress();
    if (m_request.entries.isEmpty()) {
        tellProgress(true);
        Q_EMIT ended(m_result, {});
        return;
    }
    end(make());
}

std::expected<void, ActionProblem> NewFileTask::open()
{
    if (auto valid = checkName(); !valid) {
        return valid;
    }
    auto folder = openActionFolder(m_request.folder, m_request.home);
    if (!folder) {
        return std::unexpected(std::move(folder.error()));
    }
    const auto node = nodeOf(folder->get());
    if (!node) {
        return std::unexpected(systemProblem(*folder, node.error(), QStringLiteral("Cannot read the folder")));
    }
    m_folder = std::move(*folder);
    m_folderNode = *node;
    return {};
}

std::unexpected<NewFileTask::Failure> NewFileTask::failure(const CopyFault& fault, const QByteArray& entry) const
{
    CopyFault told = fault;
    // Only a file in the entry is gone, so a second try can work.
    if (fault.kind == Kind::Source && fault.error == ENOENT && !entry.isEmpty() && canBeThere(m_folder.get(), entry)) {
        told.kind = Kind::Changed;
    }
    return std::unexpected(
        Failure{entry.isEmpty() ? m_name : entry, packProblem(m_folder, told, m_name), told.kind == Kind::Replaced});
}

NewFileTask::Result<CopiedEntry> NewFileTask::make()
{
    if (auto read = readSources(); !read) {
        QString& reason = read.error().problem.reason;
        if (const QLatin1String nothing("Nothing changed"); !reason.startsWith(nothing)) {
            reason += QLatin1String(". ") + nothing;
        }
        return std::unexpected(std::move(read.error()));
    }
    const CopyTarget target{m_folder, m_folderNode, m_path};
    HiddenEntry hidden(target, m_name, {});
    Failure failed;
    if (auto written = write(hidden); !written) {
        failed = std::move(written.error());
    } else if (auto named = hidden.takeName(1, kMaxNumber)) {
        return std::move(*named);
    } else {
        failed = failure(named.error()).error();
    }
    const QByteArrayList left = hidden.discard();
    for (const QByteArray& name : left) {
        tellHidden(failed.problem, name);
    }
    if (hidden.unseen() || !left.isEmpty()) {
        // The new file or its part goes with its folder, and another program can have moved that.
        failed.problem.targetFolder = placeOf(target);
    }
    if (const auto& unseen = hidden.unseen()) {
        failed.problem.newName = unseen->name;
        failed.problem.reason +=
            QLatin1String(". The disk does not tell if it is there with the name ") + quotedName(unseen->name);
    } else if (left.isEmpty()) {
        // An entry of another program can have the name of the new file now.
        failed.problem.reason += QLatin1String(failed.isReplaced ? "" : ". Nothing changed");
    }
    return std::unexpected(std::move(failed));
}

NewFileTask::Result<void> NewFileTask::write(HiddenEntry& hidden)
{
    m_rights = newFileRights(m_folder);
    const QByteArray part = hidden.begin();
    Descriptor file(
        ::openat(m_folder.get(), part.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    if (!file.isValid()) {
        return failure({Kind::Target, errno});
    }
    if (const auto kept = hidden.keep(nodeOf(file.get())); !kept) {
        return failure(kept.error());
    }
    if (auto filled = fill(file); !filled) {
        return filled;
    }
    if (const auto finished = finish(std::move(file)); !finished) {
        return failure(finished.error());
    }
    return {};
}

/// The content is on the disk before the file gets its name. So no power cut leaves a part
/// with that name.
std::expected<void, CopyFault> NewFileTask::finish(Descriptor file) const
{
    const auto fail = [](Kind kind, int error = 0) {
        return std::unexpected(CopyFault{kind, error});
    };
    if (::fchmod(file.get(), m_rights) != 0 && errno != EPERM && errno != EOPNOTSUPP && errno != ENOSYS) {
        return fail(Kind::Target, errno);
    }
    if (::fsync(file.get()) != 0) {
        return fail(Kind::Target, errno);
    }
    if (auto closed = closeWritten(file); !closed) {
        return closed;
    }
    if (shouldStop()) {
        return fail(Kind::Canceled);
    }
    return {};
}

void NewFileTask::end(Result<CopiedEntry> made)
{
    m_folder = Descriptor();
    if (isEnding()) {
        return;
    }
    UndoStep step;
    if (made) {
        m_result.hiddenNames = made->left;
        m_result.reason = leftNotes(*made).join(QLatin1String(". "));
        step = {m_request.action, m_request.folder, tellMade(std::move(*made), m_result)};
    } else {
        Failure& failed = made.error();
        m_result.error = failed.problem.error;
        m_result.reason = failed.problem.reason;
        m_result.nameError = failed.problem.nameError;
        m_result.folderState = failed.problem.folderState;
        m_result.hiddenNames = failed.problem.hiddenNames;
        tellFailure(std::move(failed), m_result);
    }
    tellProgress(true);
    Q_EMIT ended(m_result, step);
}

} // namespace PhosphorServiceFiles
