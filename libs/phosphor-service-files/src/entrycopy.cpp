// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "entrycopy.h"

#include "folderplace.h"
#include "newfolder.h"
#include "sourceflush.h"
#include "sourcewalk.h"
#include "treerecord.h"

#include <cerrno>
#include <optional>
#include <utility>
#include <vector>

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

/// The fault of a call that makes an entry in the hidden folder.
Done makeFault(int error)
{
    if (error == EINVAL || error == EEXIST) {
        return fail(Kind::NameRefused);
    }
    return fail(Kind::Target, error);
}

/// The same entry with the same state.
bool isUnchanged(const Node& one, const Node& other)
{
    return one.id == other.id && one.mode == other.mode && one.size == other.size && one.modified == other.modified
        && one.changed == other.changed && one.links == other.links;
}

} // namespace

class EntryCopy::Work
{
public:
    Work(const CopySource& source, const QByteArray& newName, const CopyTarget& target, const CopyProgress& progress,
         Durability durability)
        : m_source(source)
        , m_place(target)
        , m_target(target.folder)
        , m_walk(source.folder, source.name, target.node.id)
        , m_progress(progress)
        , m_isSynced(durability == Durability::Synced)
        , m_hidden(target, newName, source.name)
    {
    }
    Q_DISABLE_COPY_MOVE(Work)
    ~Work() = default;

    Done make()
    {
        Done done = copyAll();
        if (!done && done.error().path.isEmpty()) {
            done.error().path = m_path;
        }
        return done;
    }

    HiddenEntry& hidden()
    {
        return m_hidden;
    }

    QByteArrayList discard()
    {
        m_into = Descriptor();
        return m_hidden.discard();
    }

    [[nodiscard]] bool isComplete() const
    {
        return m_isComplete && m_hidden.isThere();
    }

    [[nodiscard]] bool isSourceAsRead() const
    {
        TreeRecord now;
        SourceWalk walk(m_source.folder, m_source.name, m_place.node.id);
        for (;;) {
            const auto item = walk.next();
            if (!item) {
                return false;
            }
            if (item->step == SourceWalk::Step::End) {
                now.close();
                return now == m_read;
            }
            if (item->step != SourceWalk::Step::Leave) {
                now.add(*item, walk.pathOf(*item));
            }
        }
    }

    [[nodiscard]] bool hasRead(const TreeRecord& record) const
    {
        return m_isSynced && m_isComplete && m_isReadStable && m_read == record;
    }

    [[nodiscard]] NodeId readId() const
    {
        return m_read.top();
    }

private:
    /// A folder of the copy, on the way down.
    struct Level
    {
        /// The folder that holds it.
        NodeId parent;
        /// The rights and the time come last, so that a read-only folder can be
        /// filled.
        mode_t rights = 0;
        qint64 modified = 0;
    };

    Done copyAll()
    {
        for (;;) {
            const bool isStopped = m_progress.meter.shouldStop();
            auto item = m_walk.next();
            const bool isNew = !item || item->step == SourceWalk::Step::Enter || item->step == SourceWalk::Step::Entry;
            // After the last file, the copy comes to its end. It can be the only one then.
            if (isStopped && isNew) {
                return fail(Kind::Canceled);
            }
            if (!item) {
                return std::unexpected(std::move(item.error()));
            }
            if (item->step == SourceWalk::Step::End) {
                return isStopped ? fail(Kind::Canceled) : Done();
            }
            Done done;
            if (item->step == SourceWalk::Step::Leave) {
                lookAfterRead(item->file, item->node);
                done = leaveFolder(item->file);
            } else {
                m_path = m_walk.pathOf(*item);
                m_read.add(*item, m_path);
                m_progress.onEntry(item->name);
                done = copyOne(*item);
            }
            if (!done) {
                return done;
            }
        }
    }

    /// Call it after the last text. The rights, the times and the way to the disk can still
    /// fail, and the text is there then too.
    void setComplete()
    {
        m_read.close();
        m_isComplete = true;
    }

    /// `source` is what the copy read, and `before` is its state from before that. The name
    /// can lead to another entry now, so it does not count.
    void lookAfterRead(const Descriptor& source, const Node& before)
    {
        if (m_isSynced) {
            const auto now = nodeOf(source.get());
            m_isReadStable = m_isReadStable && now && isUnchanged(*now, before);
        }
    }

    /// The open folder of the copy that gets the next entry.
    [[nodiscard]] int into() const
    {
        return m_levels.empty() ? m_target.get() : m_into.get();
    }

    Done copyOne(const SourceWalk::Item& item)
    {
        const bool isTop = m_hidden.name().isEmpty();
        const QByteArray name = isTop ? m_hidden.begin() : item.name;
        if (item.step == SourceWalk::Step::Enter) {
            return enterFolder(item, name);
        }
        return S_ISLNK(item.node.mode) ? copyLink(item, name, isTop) : copyFile(item, name, isTop);
    }

    Done enterFolder(const SourceWalk::Item& item, const QByteArray& name)
    {
        const int parent = into();
        if (::mkdirat(parent, name.constData(), 0700) != 0) {
            return makeFault(errno);
        }
        Descriptor folder(::openat(parent, name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        const auto node = folder.isValid() ? nodeOf(folder.get()) : std::unexpected(errno);
        const auto checked = node ? checkNewFolder(folder, *node,
                                                   [this] {
                                                       return ownerOnDisk();
                                                   })
                                  : std::unexpected(node.error());
        if (!checked && checked.error() == ESTALE) {
            return fail(Kind::Changed); // it has the name of the copy, and it belongs to another program
        }
        if (!checked) {
            // Only an empty folder goes. When it stays, the message names it.
            const bool isGone = ::unlinkat(parent, name.constData(), AT_REMOVEDIR) == 0;
            if (!isGone) {
                m_hidden.setThere();
            }
            return fail(Kind::Target, checked.error());
        }
        if (Done kept = m_hidden.keep(node); !kept) {
            return kept;
        }
        copyAttributes(m_walk.folder(), folder);
        m_levels.push_back({m_current, copyRights(m_walk.folder(), item.node, folder), item.node.modified});
        m_current = node->id;
        m_into = std::move(folder);
        return {};
    }

    /// One test file tells it for the whole copy.
    std::expected<uid_t, int> ownerOnDisk()
    {
        if (!m_diskOwner) {
            DiskOwner tested = testDiskOwner(m_target);
            if (!tested.left.isEmpty()) {
                m_hidden.addLeft(tested.left);
            }
            m_diskOwner = std::move(tested.owner);
        }
        return *m_diskOwner;
    }

    Done leaveFolder(const Descriptor& source)
    {
        const Level level = m_levels.back();
        m_levels.pop_back();
        Descriptor above;
        if (m_levels.empty()) {
            setComplete();
        } else {
            // As in SourceWalk: another program can move the folder.
            above = Descriptor(::openat(m_into.get(), "..", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
            const auto node = above.isValid() ? nodeOf(above.get()) : std::unexpected(errno);
            if (!node) {
                return fail(Kind::Target, node.error());
            }
            if (node->id != level.parent) {
                return fail(Kind::Changed);
            }
        }
        if (Done done = finishAndSync(source, m_into, level.rights, level.modified); !done) {
            return done;
        }
        m_into = std::move(above);
        m_current = level.parent;
        return {};
    }

    Done copyFile(const SourceWalk::Item& item, const QByteArray& name, bool isTop)
    {
        // Through the descriptor. So it is the file that the walk found, and never
        // a pipe that took its name.
        const QByteArray path = "/proc/self/fd/" + QByteArray::number(item.file.get());
        const Descriptor source(::openat(AT_FDCWD, path.constData(), O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC));
        if (!source.isValid()) {
            return fail(Kind::Source, errno);
        }
        if (m_isSynced) {
            if (const auto flushed = flushFile(source); !flushed) {
                return fail(Kind::Source, flushed.error());
            }
        }
        Descriptor file(::openat(into(), name.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
        if (!file.isValid()) {
            return makeFault(errno);
        }
        if (Done kept = m_hidden.keep(nodeOf(file.get())); !kept) {
            return kept;
        }
        const mode_t rights = copyRights(source, item.node, file);
        if (Done copied = copyContent(source, item.node, file, m_progress.meter); !copied) {
            return copied;
        }
        lookAfterRead(source, item.node);
        if (isTop) {
            setComplete();
        }
        copyAttributes(source, file);
        if (Done done = finishAndSync(source, file, rights, item.node.modified); !done) {
            return done;
        }
        return closeWritten(file);
    }

    Done copyLink(const SourceWalk::Item& item, const QByteArray& name, bool isTop)
    {
        const auto text = linkText(item.file);
        if (!text) {
            return fail(Kind::Source, text.error());
        }
        lookAfterRead(item.file, item.node);
        if (::symlinkat(text->constData(), into(), name.constData()) != 0) {
            return errno == EPERM ? fail(Kind::Target, EOPNOTSUPP) : makeFault(errno);
        }
        // While it is open, each disk keeps its id.
        const Descriptor made(::openat(into(), name.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
        const auto node = made.isValid() ? nodeOf(made.get()) : std::unexpected(errno);
        if (node && (!S_ISLNK(node->mode) || linkText(made) != text)) {
            return std::unexpected(CopyFault{Kind::Replaced, 0, name});
        }
        if (Done kept = m_hidden.keep(node); !kept) {
            return kept;
        }
        ::utimensat(into(), (isTop ? m_hidden.name() : name).constData(), CopyTimes(item.node.modified).values,
                    AT_SYMLINK_NOFOLLOW);
        if (isTop) {
            setComplete();
        }
        return {};
    }

    /// The content goes to the disk after a fault too, because the copy can be the only one
    /// then.
    [[nodiscard]] Done finishAndSync(const Descriptor& source, const Descriptor& written, mode_t rights,
                                     qint64 modified) const
    {
        Done done = finishCopy(source, written, rights, modified);
        return m_isSynced && ::fsync(written.get()) != 0 ? fail(Kind::Target, errno) : done;
    }

    const CopySource& m_source;
    const CopyTarget& m_place;
    const Descriptor& m_target;
    SourceWalk m_walk;
    const CopyProgress& m_progress;
    const bool m_isSynced;

    HiddenEntry m_hidden;
    /// Each entry of the source, as it was before the copy read it.
    TreeRecord m_read;
    /// Each entry had the same state after the copy read it.
    bool m_isReadStable = true;
    bool m_isComplete = false;
    std::optional<std::expected<uid_t, int>> m_diskOwner;

    std::vector<Level> m_levels;
    /// The folder that the copy fills now.
    Descriptor m_into;
    NodeId m_current;
    /// The path of the source that the copy works on, for a fault.
    QByteArray m_path;
};

EntryCopy::EntryCopy(const CopySource& source, const QByteArray& newName, const CopyTarget& target,
                     const CopyProgress& progress, Durability durability)
    : m_work(std::make_unique<Work>(source, newName, target, progress, durability))
{
}

EntryCopy::~EntryCopy() = default;

std::expected<void, CopyFault> EntryCopy::make()
{
    return m_work->make();
}

std::expected<CopiedEntry, CopyFault> EntryCopy::takeName(int first, int last)
{
    return m_work->hidden().takeName(first, last);
}

std::expected<CopiedEntry, CopyFault> EntryCopy::takeExactName(const QByteArray& name)
{
    return m_work->hidden().takeExactName(name);
}

bool EntryCopy::hasSafeRename() const
{
    return m_work->hidden().hasSafeRename();
}

bool EntryCopy::isComplete() const
{
    return m_work->isComplete();
}

bool EntryCopy::isSourceAsRead() const
{
    return m_work->isSourceAsRead();
}

bool EntryCopy::hasRead(const TreeRecord& record) const
{
    return m_work->hasRead(record);
}

NodeId EntryCopy::readId() const
{
    return m_work->readId();
}

CopiedEntry EntryCopy::hiddenEntry() const
{
    return m_work->hidden().entry();
}

const std::optional<CopiedEntry>& EntryCopy::unseenEntry() const
{
    return m_work->hidden().unseen();
}

QByteArrayList EntryCopy::hiddenNames() const
{
    return m_work->hidden().names();
}

QByteArrayList EntryCopy::discard()
{
    return m_work->discard();
}

} // namespace PhosphorServiceFiles
