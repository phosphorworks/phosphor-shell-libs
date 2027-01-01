// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "packtask.h"

#include "actionfolder.h"
#include "filecopy.h"
#include "folderplace.h"
#include "nametext.h"

#include <PhosphorServiceFiles/FileName.h>

#include <cerrno>
#include <utility>

#include <sys/stat.h>

namespace PhosphorServiceFiles {

namespace {

using Kind = CopyFault::Kind;
using Done = std::expected<void, CopyFault>;

Done fail(Kind kind, int error = 0)
{
    return std::unexpected(CopyFault{kind, error});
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
    : NewFileTask(request, request.name.toUtf8(), std::move(stop))
{
}

std::expected<void, ActionProblem> PackTask::checkName() const
{
    // A name that is too long gets shorter.
    if (const auto valid = checkFileName(m_request.name); !valid && valid.error() != FileNameError::TooLong) {
        return std::unexpected(nameProblem(valid.error(), m_name));
    }
    return {};
}

std::optional<PackTask::Failure> PackTask::idFailure(const QByteArray& entry, const Node& now) const
{
    auto problem = checkId(m_request.ids, entry, now, QLatin1String("Cannot pack ") + quotedName(entry));
    return problem ? std::optional(Failure{entry, std::move(*problem)}) : std::nullopt;
}

PackTask::Result<void> PackTask::readSources()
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

PackTask::Result<void> PackTask::fill(const Descriptor& archive)
{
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
    if (const auto finished = zip.finish(); !finished) {
        return failure(finished.error());
    }
    return {};
}

decltype(UndoStep::change) PackTask::tellMade(CopiedEntry made, FileActionResult& result) const
{
    result.fileNames = {made.name};
    result.count = 1;
    return Transfers{m_path, {TransferredEntry{std::move(made), {}, {}}}};
}

void PackTask::tellFailure(Failure failed, FileActionResult& result) const
{
    result.failures = {failureOf(failed.fileName, std::move(failed.problem))};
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

} // namespace PhosphorServiceFiles
