// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "treesize.h"

#include <cerrno>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>

namespace PhosphorServiceFiles {

namespace {

struct Folder
{
    QByteArray name;
    NodeId id;
};

/// The size of an entry that is no folder. The removal of a file with another name frees
/// nothing, and nobody knows where that name is. So it has no size without `linked`.
std::optional<quint64> sizeOfFile(const Node& node, std::set<NodeId>* linked)
{
    if (!S_ISREG(node.mode)) {
        return 0;
    }
    if (node.links <= 1) {
        return node.size;
    }
    if (!linked) {
        return std::nullopt;
    }
    return linked->insert(node.id).second ? node.size : 0;
}

/// A folder on the way down.
struct Level
{
    NodeId id;
    /// The folders in it that have not had their turn.
    std::vector<Folder> folders;
};

class Count
{
public:
    Count(const Node& start, const std::function<bool()>& shouldStop, std::set<NodeId>* linked)
        : m_start(start)
        , m_shouldStop(shouldStop)
        , m_linked(linked)
    {
    }

    /// False when there is no size.
    [[nodiscard]] bool run(const Descriptor& parent, const Folder& top)
    {
        if (!enter(parent, top)) {
            return false;
        }
        while (!m_levels.empty()) {
            if (std::vector<Folder>& folders = m_levels.back().folders; !folders.empty()) {
                const Folder next = std::move(folders.back());
                folders.pop_back();
                if (!enter(m_folder, next)) {
                    return false;
                }
                continue;
            }
            m_levels.pop_back();
            if (!m_levels.empty() && !leave(m_levels.back().id)) {
                return false;
            }
        }
        return true;
    }
    [[nodiscard]] quint64 size() const
    {
        return m_size;
    }

private:
    [[nodiscard]] bool enter(const Descriptor& parent, const Folder& expected)
    {
        // read() asks for each name, and an empty folder has none.
        if (m_shouldStop()) {
            return false;
        }
        Descriptor folder(
            ::openat(parent.get(), expected.name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        const auto node = folder.isValid() ? nodeOf(folder.get()) : std::unexpected(errno);
        if (!node || node->id != expected.id || !isOnMount(*node, m_start)) {
            return false;
        }
        m_folder = std::move(folder);
        m_levels.push_back({expected.id, {}});
        return read(m_levels.back());
    }

    /// Goes to the folder that holds this one now. When another program moved this
    /// folder, that is another one.
    [[nodiscard]] bool leave(const NodeId& expected)
    {
        Descriptor above(::openat(m_folder.get(), "..", O_PATH | O_DIRECTORY | O_CLOEXEC));
        const auto node = above.isValid() ? nodeOf(above.get()) : std::unexpected(errno);
        m_folder = std::move(above);
        return node && node->id == expected;
    }

    [[nodiscard]] bool read(Level& level)
    {
        const Listing listing = openListing(m_folder.get());
        if (!listing) {
            return false;
        }
        while (const char* const name = nextName(listing)) {
            const auto node = listedNodeAt(m_folder.get(), name);
            if (!node || node->mountsOnUse || !isOnMount(*node, m_start)) {
                return false;
            }
            if (S_ISDIR(node->mode)) {
                level.folders.push_back({name, node->id});
            } else {
                const auto more = sizeOfFile(*node, m_linked);
                const auto sum = more ? addSizes(m_size, *more) : std::nullopt;
                if (!sum) {
                    return false;
                }
                m_size = *sum;
            }
            if (m_shouldStop()) {
                return false;
            }
        }
        return errno == 0;
    }

    const Node m_start;
    const std::function<bool()>& m_shouldStop;
    std::set<NodeId>* const m_linked;
    Descriptor m_folder;
    std::vector<Level> m_levels;
    quint64 m_size = 0;
};

} // namespace

std::optional<quint64> addSizes(quint64 size, quint64 more)
{
    quint64 sum = 0;
    return __builtin_add_overflow(size, more, &sum) ? std::nullopt : std::optional(sum);
}

std::optional<quint64> sizeOfTree(const Descriptor& parent, const QByteArray& name, const NodeId& expected,
                                  const std::function<bool()>& shouldStop, std::set<NodeId>* linked)
{
    const auto start = nodeOf(parent.get());
    const auto top = listedNodeAt(parent.get(), name);
    if (!start || !top || top->mountsOnUse || top->id != expected || !isOnMount(*top, *start)) {
        return std::nullopt;
    }
    if (!S_ISDIR(top->mode)) {
        return sizeOfFile(*top, linked);
    }
    Count count(*start, shouldStop, linked);
    return count.run(parent, {name, expected}) ? std::optional(count.size()) : std::nullopt;
}

} // namespace PhosphorServiceFiles
