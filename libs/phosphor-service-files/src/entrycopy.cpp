// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "entrycopy.h"

#include "actionfolder.h"
#include "newfolder.h"
#include "runningcopies.h"
#include "sourceflush.h"
#include "sourcewalk.h"
#include "treerecord.h"

#include <algorithm>
#include <cerrno>
#include <climits>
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

bool isUnknownCall(int error)
{
    return errorOf(error) == FileActionError::NotSupported;
}

/// The text of an open link.
std::expected<QByteArray, int> textOf(const Descriptor& link)
{
    QByteArray text(PATH_MAX, Qt::Uninitialized);
    const ssize_t length = ::readlinkat(link.get(), "", text.data(), size_t(text.size()));
    if (length < 0) {
        return std::unexpected(errno);
    }
    text.truncate(length);
    return text;
}

/// True for the same type and the same size.
bool isAlike(const Node& one, const Node& other)
{
    return one.size == other.size && (one.mode & S_IFMT) == (other.mode & S_IFMT);
}

/// The same entry with the same state.
bool isUnchanged(const Node& one, const Node& other)
{
    return one.id == other.id && one.mode == other.mode && one.size == other.size && one.modified == other.modified
        && one.changed == other.changed && one.links == other.links;
}

/// What a second hard link led to.
struct Linked
{
    /// The new name is not surely that of the entry, because another program put its
    /// own entry at one of the two names. Both names stay.
    bool isReplaced = false;
    /// Why the entry kept its old name too, as an `errno` value, or 0.
    int error = 0;
    /// The disk gives the new name another id than the old one, as some FUSE disks
    /// do.
    std::optional<NodeId> otherId = {};
};

/// Gives an entry another name with a second hard link. It never replaces an
/// entry too, and it is there for disks that do not know `RENAME_NOREPLACE`.
///
/// `own` is the id of the entry at the old name. The old name goes only when it has
/// this id after the link. `numbersNames` allows another id at the new name.
std::expected<Linked, int> moveWithLink(int folder, const QByteArray& from, const QByteArray& to, const NodeId& own,
                                        bool numbersNames)
{
    const int fault = ::linkat(folder, from.constData(), folder, to.constData(), 0) == 0 ? 0 : errno;
    const auto before = freshNodeAt(folder, from);
    const auto after = freshNodeAt(folder, to);
    // A disk can do it and report an error.
    if (fault != 0 && (!after || after->id != own)) {
        return std::unexpected(fault);
    }
    const bool isOwn = before && before->id == own;
    Linked linked;
    if (after && after->id != own) {
        if (!numbersNames || !isOwn || !isAlike(*before, *after)) {
            linked.isReplaced = true;
            return linked;
        }
        linked.otherId = after->id;
    }
    if (isOwn) {
        const int error = ::unlinkat(folder, from.constData(), 0) == 0 ? 0 : errno;
        linked.error = error != 0 && canBeThere(folder, from) ? error : 0;
    } else if (!before && before.error() != ENOENT) {
        linked.error = before.error();
    }
    return linked;
}

} // namespace

class EntryCopy::Work
{
public:
    Work(const CopySource& source, const QByteArray& newName, const CopyTarget& target, const CopyProgress& progress,
         Durability durability)
        : m_source(source)
        , m_newName(newName)
        , m_place(target)
        , m_target(target.folder)
        , m_walk(source.folder, source.name, target.node.id)
        , m_progress(progress)
        , m_isSynced(durability == Durability::Synced)
    {
    }
    Q_DISABLE_COPY_MOVE(Work)
    ~Work()
    {
        RunningCopies::shared().end(m_id);
    }

    Done make()
    {
        Done done = copyAll();
        if (!done && done.error().path.isEmpty()) {
            done.error().path = m_path;
        }
        return done;
    }

    std::expected<CopiedEntry, CopyFault> takeName(int first, int last)
    {
        const NumberedName numbered = numberedName(m_newName, S_ISDIR(m_top.mode));
        std::expected<CopiedEntry, CopyFault> named = std::unexpected(CopyFault{Kind::Target, EEXIST, m_source.name});
        for (int number = first; number <= last && isTaken(named) && !m_unseen; ++number) {
            named = takeExactName(numbered.withNumber(number));
        }
        return named;
    }

    std::expected<CopiedEntry, CopyFault> takeExactName(const QByteArray& name)
    {
        if (auto placed = checkPlace(m_place); !placed) {
            placed.error().path = m_source.name;
            return std::unexpected(std::move(placed.error()));
        }
        std::expected<Linked, int> moved;
        if (m_usesLink) {
            moved = moveWithLink(m_target.get(), m_private, name, m_top.id, !m_hasSureId);
        } else if (const auto renamed = moveKnown(m_target.get(), m_private, m_target.get(), name, m_top.id);
                   !renamed) {
            moved = std::unexpected(renamed.error());
        }
        if (!moved) {
            moved = lookAfterFault(name, moved.error());
        }
        if (!moved) {
            const int error = moved.error();
            return std::unexpected(CopyFault{error == EINVAL ? Kind::NameRefused : Kind::Target, error, m_source.name});
        }
        if (moved->isReplaced) {
            return std::unexpected(CopyFault{Kind::Replaced, 0, name});
        }
        const auto now = freshNodeAt(m_target.get(), name);
        if (now && now->id != m_top.id && m_hasSureId) {
            // Another program replaced the hidden entry before that, so its own entry
            // has the name. Nothing here is surely the own one.
            m_hasEntry = false;
            return std::unexpected(CopyFault{Kind::Replaced, 0, name});
        }
        // The id is that of the open file. When the entry is gone already, the undo
        // tells it.
        const Node node = now ? *now : Node{.id = m_top.id, .mode = m_top.mode};
        if (moved->error != 0) {
            m_left.append(m_private);
        }
        return CopiedEntry{name, node, std::move(m_left), m_hasSureId};
    }

    [[nodiscard]] bool hasSafeRename() const
    {
        return !m_usesLink;
    }

    QByteArrayList discard()
    {
        return removeMade() + m_left;
    }

    [[nodiscard]] bool isComplete() const
    {
        if (!m_isComplete || !m_hasEntry) {
            return false;
        }
        // After a fault of the look, it counts as there, so that nobody removes it.
        const auto now = freshNodeAt(m_target.get(), m_private);
        return now ? now->id == m_top.id : now.error() != ENOENT;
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
                now.add(*item);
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

    [[nodiscard]] const std::optional<CopiedEntry>& unseenEntry() const
    {
        return m_unseen;
    }

    [[nodiscard]] CopiedEntry hiddenEntry() const
    {
        return {m_private, m_top, {}, m_hasSureId};
    }

    [[nodiscard]] QByteArrayList hiddenNames() const
    {
        QByteArrayList names;
        if (m_hasEntry && nodeAt(m_target.get(), m_private).error_or(0) != ENOENT) {
            names.append(m_private);
        }
        return names + m_left;
    }

private:
    /// The disk can have given the name, also when the first look after it failed. It can also
    /// have stopped between the two names.
    std::expected<Linked, int> lookAfterFault(const QByteArray& name, int error)
    {
        const auto there = freshNodeAt(m_target.get(), name);
        const bool isOwn = there && there->id == m_top.id;
        if (isOwn) {
            if (auto linked = moveWithLink(m_target.get(), m_private, name, m_top.id, false)) {
                return linked;
            }
        }
        const bool isRefused = !there && there.error() != ENOENT;
        const auto hidden = freshNodeAt(m_target.get(), m_private);
        // A rename takes the hidden name away. After a link, or after a rename that stopped between
        // the two names, the entry has two links. A folder can have only one.
        const bool isNotDone = hidden && hidden->id == m_top.id && (S_ISDIR(hidden->mode) || hidden->links <= 1);
        if (isOwn || (isRefused && !isNotDone)) {
            m_unseen = CopiedEntry{name, {.id = m_top.id, .mode = m_top.mode}, m_left, m_hasSureId};
            if (hidden || hidden.error() != ENOENT) {
                m_unseen->left.append(m_private);
            }
        }
        return std::unexpected(error);
    }

    [[nodiscard]] static bool isTaken(const std::expected<CopiedEntry, CopyFault>& named)
    {
        return !named && named.error().kind == Kind::Target && named.error().error == EEXIST;
    }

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
                m_read.add(*item);
                m_path =
                    item->step == SourceWalk::Step::Entry ? m_walk.pathOf(item->name) : m_walk.pathOf({}).chopped(1);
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
        const bool isTop = m_made.empty();
        QByteArray name = isTop ? privateName() : item.name;
        if (isTop) {
            m_id = name;
            m_private = name;
            RunningCopies::shared().begin(m_place.node.id, name);
        }
        if (item.step == SourceWalk::Step::Enter) {
            return enterFolder(item, name, isTop);
        }
        return S_ISLNK(item.node.mode) ? copyLink(item, name, isTop) : copyFile(item, name, isTop);
    }

    /// Keeps the id of a new entry, so that a failure can remove it again.
    Done keep(const std::expected<Node, int>& node, bool isTop)
    {
        m_hasEntry = true;
        if (!node) {
            return fail(Kind::Target, node.error());
        }
        m_made.push_back(node->id);
        if (isTop) {
            m_top = *node;
            RunningCopies::shared().setEntry(m_id, node->id);
            return findWay();
        }
        return {};
    }

    Done enterFolder(const SourceWalk::Item& item, const QByteArray& name, bool isTop)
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
            m_hasEntry = m_hasEntry || !isGone;
            return fail(Kind::Target, checked.error());
        }
        if (Done kept = keep(node, isTop); !kept) {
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
                m_left.append(tested.left);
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
        if (Done kept = keep(nodeOf(file.get()), isTop); !kept) {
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
        const auto text = textOf(item.file);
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
        if (node && (!S_ISLNK(node->mode) || textOf(made) != text)) {
            return std::unexpected(CopyFault{Kind::Replaced, 0, name});
        }
        if (Done kept = keep(node, isTop); !kept) {
            return kept;
        }
        ::utimensat(into(), (isTop ? m_private : name).constData(), CopyTimes(item.node.modified).values,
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

    /// Finds the call that will give the copy its name, before the long work. The
    /// new hidden name has the name of the source at its end, so a disk that
    /// refuses a character tells it now.
    Done findWay()
    {
        const QByteArray start = m_private + ' ';
        const QByteArray named = start + NumberedName{m_newName, {}}.withNumber(1, kMaxFileNameBytes - start.size());
        const auto moved = moveKnown(m_target.get(), m_private, m_target.get(), named, m_top.id);
        if (moved) {
            m_private = named;
            return {};
        }
        if (moved.error() == ENAMETOOLONG) {
            return {};
        }
        // The disk can have done it, or have stopped between the two names.
        if (!isUnknownCall(moved.error()) || canBeThere(m_target.get(), named)) {
            m_second = named;
            return fail(Kind::Target, moved.error());
        }
        const QByteArray other = privateName();
        if (moveKnown(m_target.get(), m_private, m_target.get(), other, m_top.id)) {
            m_private = other;
            return fail(Kind::NameRefused);
        }
        // The kernel gives no second hard link to a folder, so a folder ends here.
        const auto linked = moveWithLink(m_target.get(), m_private, other, m_top.id, true);
        if (!linked) {
            m_second = other;
            return fail(Kind::CannotPromise);
        }
        if (linked->isReplaced) {
            return std::unexpected(CopyFault{Kind::Replaced, 0, other});
        }
        if (linked->otherId) {
            m_hasSureId = false;
            // While it is open, the disk keeps its id.
            m_open = Descriptor(::openat(m_target.get(), other.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
            const auto node = m_open.isValid() ? nodeOf(m_open.get()) : std::unexpected(errno);
            // Another program can replace the name before the opening. The id tells nothing on such a disk.
            if (node && !isAlike(*node, m_top)) {
                return std::unexpected(CopyFault{Kind::Replaced, 0, other});
            }
            m_top.id = node ? node->id : *linked->otherId;
            m_made.push_back(m_top.id);
            RunningCopies::shared().setEntry(m_id, m_top.id);
        }
        if (linked->error != 0) {
            m_second = other;
            return fail(Kind::Target, linked->error);
        }
        m_private = other;
        m_usesLink = true;
        return {};
    }

    /// Removes what this copy made, and nothing else. Gives the names that stay.
    QByteArrayList removeMade()
    {
        QByteArrayList left;
        if (!m_hasEntry) {
            return left;
        }
        m_into = Descriptor();
        std::ranges::sort(m_made);
        for (const QByteArray& name : {m_private, m_second}) {
            if (!name.isEmpty() && !remove(name)) {
                left.append(name);
            }
        }
        return left;
    }

    /// False when a part stays. Steps over each entry that it cannot take.
    bool remove(const QByteArray& name)
    {
        const auto isOwn = [this](const Node& node) {
            return std::ranges::binary_search(m_made, node.id);
        };
        const auto top = nodeAt(m_target.get(), name);
        if (!top) {
            return top.error() == ENOENT;
        }
        if (!isOwn(*top)) {
            return false;
        }
        SourceWalk walk(m_target, name);
        for (;;) {
            const auto item = walk.next();
            if (item && item->step == SourceWalk::Step::End) {
                break;
            }
            if (!item || !isOwn(item->node)) {
                continue;
            }
            const int folder = walk.folder().isValid() ? walk.folder().get() : m_target.get();
            switch (item->step) {
            case SourceWalk::Step::Enter:
                ::fchmod(folder, 0700); // it can have the rights of the source already
                break;
            case SourceWalk::Step::Leave:
                ::unlinkat(folder, item->name.constData(), AT_REMOVEDIR);
                break;
            default:
                ::unlinkat(folder, item->name.constData(), 0);
            }
        }
        const auto left = nodeAt(m_target.get(), name);
        return !left && left.error() == ENOENT;
    }

    const CopySource& m_source;
    const QByteArray m_newName;
    const CopyTarget& m_place;
    const Descriptor& m_target;
    SourceWalk m_walk;
    const CopyProgress& m_progress;
    const bool m_isSynced;

    /// The first hidden name, for `RunningCopies`.
    QByteArray m_id;
    /// The hidden name.
    QByteArray m_private;
    /// A second hidden name, only after a fault.
    QByteArray m_second;
    /// A call made the entry with the hidden name.
    bool m_hasEntry = false;
    /// The entry with this name.
    Node m_top;
    bool m_usesLink = false;
    /// False on a disk that gives each name its own id (`Linked::otherId`).
    bool m_hasSureId = true;
    /// Only on such a disk: the entry with the hidden name.
    Descriptor m_open;
    /// Each entry of the source, as it was before the copy read it.
    TreeRecord m_read;
    /// Each entry had the same state after the copy read it.
    bool m_isReadStable = true;
    bool m_isComplete = false;
    /// Each entry that this copy made.
    std::vector<NodeId> m_made;

    /// Hidden names that stay in each case.
    QByteArrayList m_left;
    /// The complete copy, when it can have its name and no look proved it.
    std::optional<CopiedEntry> m_unseen;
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
    return m_work->takeName(first, last);
}

std::expected<CopiedEntry, CopyFault> EntryCopy::takeExactName(const QByteArray& name)
{
    return m_work->takeExactName(name);
}

bool EntryCopy::hasSafeRename() const
{
    return m_work->hasSafeRename();
}

std::expected<void, CopyFault> checkPlace(const CopyTarget& target)
{
    const Descriptor there(::openat(AT_FDCWD, target.path.constData(), O_PATH | O_DIRECTORY | O_CLOEXEC));
    const auto node = there.isValid() ? nodeOf(there.get()) : std::unexpected(errno);
    if (node) {
        return node->id == target.node.id ? Done() : fail(Kind::TargetMoved);
    }
    const bool isGone = node.error() == ENOENT || node.error() == ENOTDIR || node.error() == ELOOP;
    return isGone ? fail(Kind::TargetMoved) : fail(Kind::PlaceUnknown, node.error());
}

TargetFolder placeOf(const CopyTarget& target)
{
    const auto placed = checkPlace(target);
    return placed ? TargetFolder::AtItsPlace : placeAfter(target.folder, placed.error());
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
    return m_work->hiddenEntry();
}

const std::optional<CopiedEntry>& EntryCopy::unseenEntry() const
{
    return m_work->unseenEntry();
}

QByteArrayList EntryCopy::hiddenNames() const
{
    return m_work->hiddenNames();
}

QByteArrayList EntryCopy::discard()
{
    return m_work->discard();
}

} // namespace PhosphorServiceFiles
