// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "disklooker.h"

#include "actionfolder.h"
#include "entrymove.h"
#include "folderplace.h"

#include <PhosphorServiceFiles/NodeId.h>

#include <cerrno>
#include <expected>
#include <optional>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>

namespace PhosphorServiceFiles {

namespace {

/// As many as the kernel follows.
constexpr int kMaxLinks = 40;

/// The entry that the text of a link in `own` leads to. The kernel mounts each disk on the way that is mounted only on
/// demand, also with AT_NO_AUTOMOUNT. So this goes from folder to folder, and it stops at such a one.
std::optional<Node> targetOf(const Descriptor& own, const QByteArray& text)
{
    const auto start = [&own](const QByteArray& path) {
        return Descriptor(::openat(own.get(), path.startsWith('/') ? "/" : ".", O_PATH | O_DIRECTORY | O_CLOEXEC));
    };
    Descriptor here = start(text);
    QByteArrayList parts = text.split('/');
    for (int links = 0; here.isValid() && !parts.isEmpty();) {
        const QByteArray part = parts.takeFirst();
        if (part.isEmpty() || part == ".") {
            continue;
        }
        if (isAutomount(here)) {
            return std::nullopt;
        }
        Descriptor next(::openat(here.get(), part.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
        const auto node = next.isValid() ? nodeOf(next.get()) : std::unexpected(errno);
        if (!node || node->mountsOnUse) {
            return std::nullopt;
        }
        if (!S_ISLNK(node->mode)) {
            here = std::move(next);
            continue;
        }
        const auto inner = linkText(next);
        if (!inner || ++links > kMaxLinks) {
            return std::nullopt;
        }
        if (inner->startsWith('/')) {
            here = start(*inner);
        }
        parts = inner->split('/') + parts;
    }
    const auto node = here.isValid() ? nodeOf(here.get()) : std::unexpected(errno);
    return node && !isAutomount(here) ? std::optional(*node) : std::nullopt;
}

/// It mounts no disk that is mounted only on demand, and such a disk is another one.
bool isOnDiskOf(const Descriptor& own, const Node& holder, const FolderRow& icon)
{
    const auto entry = openEntryIn(own, icon.name, nodeIdFromText(icon.id));
    if (!entry) {
        return false;
    }
    std::optional<Node> target = entry->node;
    if (S_ISLNK(target->mode)) {
        const auto text = linkText(entry->entry);
        target = text ? targetOf(own, *text) : std::nullopt;
    }
    if (!target || !S_ISDIR(target->mode) || target->mountsOnUse || !isOneDisk(holder, *target)) {
        return false;
    }
    // A slow disk gives time for a change, and the answer is only for the entry that the user saw.
    const auto now = listedNodeAt(own.get(), icon.name);
    return now && now->id == entry->node.id;
}

} // namespace

DiskLooker::DiskLooker(std::shared_ptr<const std::atomic<bool>> canceled)
    : m_canceled(std::move(canceled))
{
}

void DiskLooker::look(const QString& folder, const QString& home, const std::vector<FolderRow>& icons)
{
    {
        const auto own = openActionFolder(folder, home);
        const auto holder = own ? nodeOf(own->get()) : std::unexpected(0);
        Q_EMIT opened();
        for (const FolderRow& icon : icons) {
            if (*m_canceled) {
                break;
            }
            Q_EMIT answered(holder && isOnDiskOf(*own, *holder, icon));
        }
    }
    // The owner waits for this thread now, so the folder is closed before.
    Q_EMIT ended();
}

} // namespace PhosphorServiceFiles
