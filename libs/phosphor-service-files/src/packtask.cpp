// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "packtask.h"

#include "actionfolder.h"
#include "entrytransfer.h"
#include "filecopy.h"
#include "folderplace.h"
#include "nametext.h"

#include <PhosphorServiceFiles/FileName.h>

#include <QFile>

#include <cerrno>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

using Kind = CopyFault::Kind;
using Done = std::expected<void, CopyFault>;

Done fail(Kind kind, int error = 0)
{
    return std::unexpected(CopyFault{kind, error});
}

/// The rights that the folder and the user give to a new file. A file with no name tells them, so
/// no content is ever in a file with these rights. On a disk with no such files, the archive is
/// only for the user.
mode_t newFileRights(const Descriptor& folder)
{
    const Descriptor file(::openat(folder.get(), ".", O_WRONLY | O_TMPFILE | O_CLOEXEC, 0666));
    const auto node = file.isValid() ? nodeOf(file.get()) : std::unexpected(errno);
    return node ? node->mode & 0666 : 0600;
}

/// What the rights of an open folder leave for a file in it. To read that file by its path, a user
/// needs the right to search the folder too.
mode_t rightsIn(const Descriptor& folder, const Node& node, const Descriptor& archive)
{
    mode_t rights = copyRights(folder, node, archive);
    for (const mode_t both : {S_IRGRP | S_IXGRP, S_IROTH | S_IXOTH}) {
        if ((rights & both) != both) {
            rights &= ~both;
        }
    }
    return rights | S_IRUSR | S_IWUSR;
}

} // namespace

PackTask::PackTask(TransferRequest request, TransferStop stop)
    : TransferTask(request.id, std::move(stop))
    , m_request(std::move(request))
    , m_name(m_request.name.toUtf8())
    , m_path(QFile::encodeName(m_request.folder))
{
    m_result.id = m_request.id;
    m_result.action = m_request.action;
}

void PackTask::run()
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
    end(pack());
}

std::expected<void, ActionProblem> PackTask::open()
{
    // A name that is too long gets shorter.
    if (const auto valid = checkFileName(m_request.name); !valid && valid.error() != FileNameError::TooLong) {
        return std::unexpected(nameProblem(valid.error(), m_name));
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

std::unexpected<PackTask::Failure> PackTask::failure(const CopyFault& fault, const QByteArray& entry) const
{
    CopyFault told = fault;
    // Only a file in the entry is gone, so a second try can work.
    if (fault.kind == Kind::Source && fault.error == ENOENT && !entry.isEmpty() && canBeThere(m_folder.get(), entry)) {
        told.kind = Kind::Changed;
    }
    return std::unexpected(
        Failure{entry.isEmpty() ? m_name : entry, packProblem(m_folder, told, m_name), told.kind == Kind::Replaced});
}

std::optional<PackTask::Failure> PackTask::idFailure(const QByteArray& entry, const Node& now) const
{
    auto problem = checkId(m_request.ids, entry, now, QLatin1String("Cannot pack ") + quotedName(entry));
    return problem ? std::optional(Failure{entry, std::move(*problem)}) : std::nullopt;
}

PackTask::Result<CopiedEntry> PackTask::pack()
{
    if (auto counted = countAll(); !counted) {
        counted.error().problem.reason += QLatin1String(". Nothing changed");
        return std::unexpected(std::move(counted.error()));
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
        // The archive or its part goes with its folder, and another program can have moved that.
        failed.problem.targetFolder = placeOf(target);
    }
    if (const auto& unseen = hidden.unseen()) {
        failed.problem.newName = unseen->name;
        failed.problem.reason +=
            QLatin1String(". The disk does not tell if it is there with the name ") + quotedName(unseen->name);
    } else if (left.isEmpty()) {
        // An entry of another program can have the name of the archive now.
        failed.problem.reason += QLatin1String(failed.isReplaced ? "" : ". Nothing changed");
    }
    return std::unexpected(std::move(failed));
}

PackTask::Result<void> PackTask::countAll()
{
    const Check check = [](const SourceWalk::Item&, const QByteArray& path) {
        return canPackPath(path) ? std::nullopt : std::optional(CopyFault{Kind::NameNotPackable, 0, path});
    };
    bool isKnown = true;
    for (const QByteArray& name : m_request.entries) {
        if (auto valid = checkEntryName(name); !valid) {
            return std::unexpected(Failure{name, std::move(valid.error())});
        }
        if (const auto node = nodeAt(m_folder.get(), name)) {
            if (auto failed = idFailure(name, *node)) {
                return std::unexpected(std::move(*failed));
            }
        }
        const Load load = count(m_folder, name, m_folderNode.id, check);
        if (shouldStop()) {
            return failure({Kind::Canceled}, name);
        }
        if (load.fault) {
            return failure(*load.fault, name);
        }
        isKnown = isKnown && load.isKnown;
        m_loads.push_back(load);
    }
    m_progress.isTotalKnown = isKnown;
    tellProgress();
    return {};
}

PackTask::Result<void> PackTask::write(HiddenEntry& hidden)
{
    m_rights = newFileRights(m_folder);
    const QByteArray part = hidden.begin();
    Descriptor archive(
        ::openat(m_folder.get(), part.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    if (!archive.isValid()) {
        return failure({Kind::Target, errno});
    }
    if (const auto kept = hidden.keep(nodeOf(archive.get())); !kept) {
        return failure(kept.error());
    }
    if (hasAccessList(archive)) {
        // It is the default one of the folder. The bits of the group are the most that it gives to
        // anyone, and a packed file can be closed for a user of the list.
        m_rights &= ~mode_t(S_IRWXG);
    }
    ZipWriter zip(archive);
    if (const auto begun = zip.begin(); !begun) {
        return failure(begun.error());
    }
    for (std::size_t i = 0; i < m_loads.size(); ++i) {
        const FileTransferProgress before = m_progress;
        if (auto added = addEntry(zip, m_request.entries[qsizetype(i)], archive); !added) {
            return added;
        }
        setDone(before, m_loads[i]);
        tellProgress();
    }
    if (const auto finished = finish(zip, std::move(archive)); !finished) {
        return failure(finished.error());
    }
    return {};
}

PackTask::Result<void> PackTask::addEntry(ZipWriter& zip, const QByteArray& name, const Descriptor& archive)
{
    const CopyProgress progress = copyProgress();
    SourceWalk walk(m_folder, name, m_folderNode.id);
    for (bool isFirst = true;; isFirst = false) {
        if (shouldStop()) {
            return failure({Kind::Canceled}, name);
        }
        const auto item = walk.next();
        if (!item) {
            return failure(item.error(), name);
        }
        if (item->step == SourceWalk::Step::End) {
            return {};
        }
        if (item->step == SourceWalk::Step::Leave) {
            // Not before its files, because the user can take rights away from the folder during the work.
            const auto now = nodeOf(item->file.get());
            if (!now) {
                return failure({Kind::Source, now.error(), walk.pathOf(*item)}, name);
            }
            m_rights &= rightsIn(item->file, *now, archive);
            continue;
        }
        if (isFirst) {
            if (auto failed = idFailure(name, item->node)) {
                return std::unexpected(std::move(*failed));
            }
        }
        progress.onEntry(item->name);
        const QByteArray path = walk.pathOf(*item);
        if (auto added = addItem(zip, *item, path, archive, progress.meter); !added) {
            CopyFault& fault = added.error();
            if (fault.kind == Kind::Target) {
                return failure(fault); // the archive itself
            }
            fault.path = path;
            return failure(fault, name);
        }
    }
}

Done PackTask::addItem(ZipWriter& zip, const SourceWalk::Item& item, const QByteArray& path, const Descriptor& archive,
                       const CopyMeter& meter)
{
    if (!canPackPath(path)) {
        return fail(Kind::NameNotPackable); // new since the count
    }
    if (item.step == SourceWalk::Step::Enter) {
        return zip.addFolder(path, item.node);
    }
    if (S_ISLNK(item.node.mode)) {
        const auto text = linkText(item.file);
        return text ? zip.addLink(path, item.node, *text) : fail(Kind::Source, text.error());
    }
    const Descriptor source = openFound(item.file);
    if (!source.isValid()) {
        return fail(Kind::Source, errno);
    }
    m_rights &= copyRights(source, item.node, archive) | S_IRUSR | S_IWUSR;
    return zip.addFile(path, item.node, source, meter);
}

/// The content is on the disk before the archive gets its name. So no power cut leaves a part
/// with that name.
Done PackTask::finish(ZipWriter& zip, Descriptor archive) const
{
    if (Done finished = zip.finish(); !finished) {
        return finished;
    }
    if (::fchmod(archive.get(), m_rights) != 0 && errno != EPERM && errno != EOPNOTSUPP && errno != ENOSYS) {
        return fail(Kind::Target, errno);
    }
    if (::fsync(archive.get()) != 0) {
        return fail(Kind::Target, errno);
    }
    if (Done closed = closeWritten(archive); !closed) {
        return closed;
    }
    return shouldStop() ? fail(Kind::Canceled) : Done();
}

void PackTask::end(Result<CopiedEntry> packed)
{
    m_folder = Descriptor();
    if (isEnding()) {
        return;
    }
    UndoStep step;
    if (packed) {
        m_result.fileNames = {packed->name};
        m_result.count = 1;
        m_result.hiddenNames = packed->left;
        m_result.reason = leftNotes(*packed).join(QLatin1String(". "));
        step = {m_request.action, m_request.folder, Transfers{m_path, {TransferredEntry{std::move(*packed), {}, {}}}}};
    } else {
        Failure& failed = packed.error();
        m_result.error = failed.problem.error;
        m_result.reason = failed.problem.reason;
        m_result.nameError = failed.problem.nameError;
        m_result.folderState = failed.problem.folderState;
        m_result.hiddenNames = failed.problem.hiddenNames;
        m_result.failures = {failureOf(failed.fileName, std::move(failed.problem))};
    }
    tellProgress(true);
    Q_EMIT ended(m_result, step);
}

} // namespace PhosphorServiceFiles
