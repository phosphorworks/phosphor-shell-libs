// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "propertyreader.h"

#include "actionfolder.h"
#include "entrymove.h"
#include "filetype.h"
#include "treesize.h"

#include <PhosphorServiceFiles/FileName.h>
#include <PhosphorServiceFiles/NodeId.h>

#include <QMimeDatabase>

#include <cerrno>
#include <expected>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

struct Entry
{
    QByteArray name;
    Node node;
};

struct Facts
{
    /// The name of the type. Empty for a link.
    QString type;
    std::optional<bool> canRead;
    std::optional<bool> canChange;
};

/// The open entry itself counts, and not what has its name now. Nothing when the system does not tell.
std::optional<bool> isAllowed(const Descriptor& entry, int rights)
{
    if (::faccessat(entry.get(), "", rights, AT_EMPTY_PATH | AT_EACCESS) == 0) {
        return true;
    }
    return errno == EACCES || errno == EROFS || errno == EPERM ? std::optional(false) : std::nullopt;
}

std::expected<Facts, ActionProblem> factsOf(const Descriptor& own, const HeldIcon& held, const QByteArray& name,
                                            const QMimeDatabase& types)
{
    Facts facts;
    if (S_ISLNK(held.node.mode)) {
        return facts;
    }
    const int inFolder = S_ISDIR(held.node.mode) ? X_OK : 0;
    facts.canRead = isAllowed(held.entry, R_OK | inFolder);
    facts.canChange = isAllowed(held.entry, W_OK | inFolder);
    facts.type = S_ISREG(held.node.mode) ? typeOfRegularFile(types, own.get(), name, O_NOFOLLOW)
                                         : typeOfSpecialFile(held.node.mode);
    // The type comes from the name, so another file can have it by now.
    const auto now = listedNodeAt(own.get(), name);
    if (!now || now->id != held.node.id) {
        return std::unexpected(
            ActionProblem{.error = FileActionError::ChangedSince,
                          .reason = QLatin1String("The entry changed while its properties were read")});
    }
    return facts;
}

/// Each part must have the value.
std::optional<bool> both(std::optional<bool> a, std::optional<bool> b)
{
    return a && b ? std::optional(*a && *b) : std::nullopt;
}

FilePropertiesResult failed(quint64 id, const ActionProblem& problem)
{
    FilePropertiesResult result;
    result.id = id;
    result.error = problem.error;
    result.nameError = problem.nameError;
    result.folderState = problem.folderState;
    result.reason = problem.reason;
    return result;
}

} // namespace

PropertyReader::PropertyReader(std::shared_ptr<const std::atomic<bool>> canceled)
    : m_canceled(std::move(canceled))
{
}

void PropertyReader::read(const PropertyRequest& request)
{
    readEntries(request);
    // The owner waits for this thread now, so each file is closed before.
    Q_EMIT ended();
}

void PropertyReader::readEntries(const PropertyRequest& request)
{
    const auto own = openActionFolder(request.folder, request.home);
    if (!own) {
        Q_EMIT found(failed(request.id, own.error()));
        return;
    }
    if (request.fileNames.isEmpty()) {
        Q_EMIT found(failed(request.id,
                            {.error = FileActionError::SourceMissing, .reason = QLatin1String("There is no entry")}));
        return;
    }

    const QMimeDatabase types;
    std::vector<Entry> entries;
    std::optional<Facts> all;
    for (qsizetype i = 0; i < request.fileNames.size(); ++i) {
        if (*m_canceled) {
            return;
        }
        const QByteArray& name = request.fileNames[i];
        const auto held = openEntryIn(*own, name, nodeIdFromText(request.fileIds.value(i)));
        if (!held) {
            Q_EMIT found(failed(request.id, held.error()));
            return;
        }
        auto facts = factsOf(*own, *held, name, types);
        if (!facts) {
            Q_EMIT found(failed(request.id, facts.error()));
            return;
        }
        if (all) {
            facts->canRead = both(all->canRead, facts->canRead);
            facts->canChange = both(all->canChange, facts->canChange);
            if (facts->type != all->type) {
                facts->type.clear();
            }
        }
        all = std::move(*facts);
        entries.push_back({name, held->node});
    }

    FilePropertiesResult result;
    result.id = request.id;
    result.typeText = all->type.isEmpty() ? QString() : displayText(types.mimeTypeForName(all->type).comment());
    result.isAccessKnown = all->canRead && all->canChange;
    result.canRead = result.isAccessKnown && *all->canRead;
    result.canChange = result.isAccessKnown && *all->canChange;
    Q_EMIT found(result);

    quint64 size = 0;
    std::set<NodeId> linked;
    for (const Entry& entry : entries) {
        if (*m_canceled) {
            return;
        }
        const auto more = S_ISLNK(entry.node.mode) ? std::nullopt
                                                   : sizeOfTree(
                                                         *own, entry.name, entry.node.id,
                                                         [this] {
                                                             return m_canceled->load();
                                                         },
                                                         &linked);
        const auto sum = more ? addSizes(size, *more) : std::nullopt;
        if (!sum) {
            Q_EMIT unsized(request.id);
            return;
        }
        size = *sum;
    }
    Q_EMIT sized(request.id, size);
}

} // namespace PhosphorServiceFiles
