// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "sourcewalk.h"

#include "runningcopies.h"

#include <cerrno>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>

namespace PhosphorServiceFiles {

SourceWalk::SourceWalk(const Descriptor& parent, QByteArray name, std::optional<NodeId> forbidden, Specials specials)
    : m_parent(parent)
    , m_name(std::move(name))
    , m_forbidden(forbidden)
    , m_specials(specials)
{
}

QByteArray SourceWalk::pathOf(const QByteArray& name) const
{
    QByteArray path;
    for (const Level& level : m_levels) {
        path += level.name + '/';
    }
    return path + name;
}

std::expected<SourceWalk::Item, CopyFault> SourceWalk::next()
{
    for (;;) {
        std::expected<std::optional<Item>, CopyFault> item;
        if (!m_start) {
            item = open(m_parent, m_name);
            if (!item) {
                m_start.emplace();
            }
        } else if (m_levels.empty()) {
            return Item{};
        } else if (Level& level = m_levels.back(); level.next < level.names.size()) {
            const QByteArray name = level.names[level.next++];
            item = open(m_folder, name);
        } else {
            item = leave();
            if (!item) {
                m_levels.clear();
            }
        }
        if (!item) {
            return std::unexpected(std::move(item.error()));
        }
        if (*item) {
            return std::move(**item);
        }
    }
}

std::expected<std::optional<SourceWalk::Item>, CopyFault> SourceWalk::open(const Descriptor& parent,
                                                                           const QByteArray& name)
{
    const auto fault = [&](CopyFault::Kind kind, int error = 0) {
        return std::unexpected(CopyFault{kind, error, pathOf(name)});
    };
    const bool canBePart = !m_levels.empty() && isPrivateName(name);
    Descriptor found(::openat(parent.get(), name.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
    if (!found.isValid()) {
        if (canBePart && errno == ENOENT) {
            return std::nullopt; // that copy got its name just now
        }
        return fault(CopyFault::Kind::Source, errno);
    }
    const auto node = nodeOf(found.get());
    if (!node) {
        return fault(CopyFault::Kind::Source, node.error());
    }
    if (canBePart) {
        if (RunningCopies::shared().has(m_levels.back().node.id, name, node->id)) {
            return std::nullopt;
        }
        // The other copy can have ended since the call that found the entry. Then the
        // entry has another name now.
        const auto now = freshNodeAt(parent.get(), name);
        if (now ? now->id != node->id : now.error() == ENOENT) {
            return std::nullopt;
        }
    }
    // The same folder has the same id through each link and each mount. So this comes before the look at the mount.
    if (m_forbidden && node->id == *m_forbidden) {
        return fault(CopyFault::Kind::IntoItself);
    }
    if (!m_start) {
        m_start = *node;
    } else if (!isOnMount(*node, *m_start)) {
        return fault(CopyFault::Kind::OtherMount);
    }
    const bool isSpecial = !S_ISREG(node->mode) && !S_ISLNK(node->mode) && !S_ISDIR(node->mode);
    if (isSpecial && m_specials == Specials::Refuse) {
        return fault(CopyFault::Kind::SpecialFile);
    }
    if (!S_ISDIR(node->mode)) {
        return Item{Step::Entry, name, *node, std::move(found)};
    }

    Descriptor folder(::openat(found.get(), ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!folder.isValid()) {
        return fault(CopyFault::Kind::Source, errno);
    }
    // All names at once. So the list has an end when the folder gets new files
    // during the walk.
    const Listing listing = openListing(folder.get());
    if (!listing) {
        return fault(CopyFault::Kind::Source, errno);
    }
    const NodeId holder = m_levels.empty() ? NodeId{} : m_levels.back().node.id;
    Level level{name, *node, holder, {}};
    while (const char* const item = nextName(listing)) {
        level.names.append(item);
    }
    if (errno != 0) {
        return fault(CopyFault::Kind::Source, errno);
    }
    m_levels.push_back(std::move(level));
    m_folder = std::move(folder);
    return Item{Step::Enter, name, *node, Descriptor()};
}

Descriptor openFound(const Descriptor& file)
{
    const QByteArray path = "/proc/self/fd/" + QByteArray::number(file.get());
    return Descriptor(::openat(AT_FDCWD, path.constData(), O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC));
}

std::expected<SourceWalk::Item, CopyFault> SourceWalk::leave()
{
    const Level level = std::move(m_levels.back());
    m_levels.pop_back();
    if (m_levels.empty()) {
        return Item{Step::Leave, level.name, level.node, std::exchange(m_folder, Descriptor())};
    }
    // ".." is the folder that holds this one now. When another program moved
    // this folder, that is a folder with other files.
    Descriptor above(::openat(m_folder.get(), "..", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    const auto node = above.isValid() ? nodeOf(above.get()) : std::unexpected(errno);
    if (!node) {
        return std::unexpected(CopyFault{CopyFault::Kind::Source, node.error(), pathOf(level.name)});
    }
    if (node->id != level.parent) {
        return std::unexpected(CopyFault{CopyFault::Kind::Changed, 0, pathOf(level.name)});
    }
    return Item{Step::Leave, level.name, level.node, std::exchange(m_folder, std::move(above))};
}

} // namespace PhosphorServiceFiles
