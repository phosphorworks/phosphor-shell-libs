// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "templatetask.h"

#include "filecopy.h"
#include "nametext.h"
#include "sourcewalk.h"

#include <cerrno>
#include <optional>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>

namespace PhosphorServiceFiles {

namespace {

using Kind = CopyFault::Kind;

/// Opens the folder of an absolute path, which ends with "/".
Descriptor openFolderOf(const QByteArray& path)
{
    if (!path.startsWith('/') || path.contains('\0')) {
        errno = ENOENT;
        return Descriptor();
    }
    return Descriptor(::openat(AT_FDCWD, path.constData(), O_PATH | O_DIRECTORY | O_CLOEXEC));
}

/// An old handle of a network disk means that the template or its folder is gone. So the list reads the folder again.
CopyFault withGoneTemplate(CopyFault fault)
{
    if (fault.kind == Kind::Source && fault.error == ESTALE) {
        fault.error = ENOENT;
    }
    return fault;
}

} // namespace

TemplateTask::TemplateTask(TransferRequest request, TransferStop stop)
    : NewFileTask(request, request.entries.constFirst().sliced(request.entries.constFirst().lastIndexOf('/') + 1),
                  std::move(stop))
{
}

std::expected<void, ActionProblem> TemplateTask::checkName() const
{
    return checkEntryName(m_name);
}

NewFileTask::Result<void> TemplateTask::readSources()
{
    const auto failed = [this](ActionProblem problem) {
        return std::unexpected(Failure{m_name, std::move(problem)});
    };
    const QByteArray& path = m_request.entries.constFirst();
    const Descriptor folder = openFolderOf(path.first(path.lastIndexOf('/') + 1));
    if (!folder.isValid()) {
        return failure(withGoneTemplate({Kind::Source, errno, m_name}));
    }
    const auto id = m_request.ids->constFind(path);
    auto held = openEntryIn(folder, m_name, id != m_request.ids->constEnd() ? std::optional(*id) : std::nullopt);
    if (!held) {
        ActionProblem& problem = held.error();
        if (problem.error == FileActionError::FolderUnusable) {
            // That tells about the folder of the new file, and the folder of the template is gone.
            problem.error = FileActionError::SourceMissing;
            problem.folderState = FolderState::Ready;
        }
        return failed(std::move(problem));
    }
    if (!S_ISREG(held->node.mode)) {
        return failed({.error = FileActionError::NotSupported,
                       .reason = quotedName(m_name) + QLatin1String(" is not a plain file")});
    }
    m_template = std::move(*held);
    m_progress.bytesTotal = m_template.node.size;
    m_progress.entriesTotal = 1;
    m_progress.isTotalKnown = true;
    tellProgress();
    return {};
}

NewFileTask::Result<void> TemplateTask::fill(const Descriptor& file)
{
    const CopyProgress progress = copyProgress();
    progress.onEntry(m_name);
    const Descriptor source = openFound(m_template.entry);
    if (!source.isValid()) {
        return failure(withGoneTemplate({Kind::Source, errno, m_name}));
    }
    if (auto copied = copyContent(source, m_template.node, file, progress.meter); !copied) {
        CopyFault& fault = copied.error();
        if (fault.kind != Kind::Target) {
            fault.path = m_name;
        }
        return failure(withGoneTemplate(fault));
    }
    // At the end, because the user can take rights away from the template during the copy.
    const auto now = nodeOf(source.get());
    if (!now) {
        return failure(withGoneTemplate({Kind::Source, now.error(), m_name}));
    }
    const mode_t readable = copyRights(source, *now, file);
    m_rights &= readable | S_IRUSR | S_IWUSR;
    if ((readable & (S_IRGRP | S_IROTH)) != (S_IRGRP | S_IROTH) && hasAccessList(file)) {
        // It is the default one of the folder, and the template can be closed for a user of the list.
        m_rights &= ~mode_t(S_IRWXG);
    }
    m_progress.entriesDone = 1;
    return {};
}

decltype(UndoStep::change) TemplateTask::tellMade(CopiedEntry made, FileActionResult& result) const
{
    result.fileName = made.name;
    return MadeEntry{made.name, made.node, {}};
}

void TemplateTask::tellFailure(Failure failed, FileActionResult& result) const
{
    result.fileName = std::move(failed.problem.newName);
}

} // namespace PhosphorServiceFiles
