// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "hiddenentry.h"

#include "folderplace.h"
#include "nametext.h"
#include "runningcopies.h"
#include "sourcewalk.h"

#include <algorithm>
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

bool isUnknownCall(int error)
{
    return errorOf(error) == FileActionError::NotSupported;
}

/// True for the same type and the same size.
bool isAlike(const Node& one, const Node& other)
{
    return one.size == other.size && (one.mode & S_IFMT) == (other.mode & S_IFMT);
}

bool isTaken(const std::expected<CopiedEntry, CopyFault>& named)
{
    return !named && named.error().kind == Kind::Target && named.error().error == EEXIST;
}

} // namespace

/// What a second hard link led to.
struct HiddenEntry::Linked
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

HiddenEntry::HiddenEntry(const CopyTarget& target, QByteArray newName, QByteArray faultName)
    : m_place(target)
    , m_target(target.folder)
    , m_newName(std::move(newName))
    , m_faultName(std::move(faultName))
{
}

HiddenEntry::~HiddenEntry()
{
    RunningCopies::shared().end(m_id);
}

QByteArray HiddenEntry::begin()
{
    m_id = privateName();
    m_private = m_id;
    RunningCopies::shared().begin(m_place.node.id, m_id);
    return m_private;
}

Done HiddenEntry::keep(const std::expected<Node, int>& node)
{
    m_hasEntry = true;
    if (!node) {
        return fail(Kind::Target, node.error());
    }
    const bool isTop = m_made.empty();
    m_made.push_back(node->id);
    if (isTop) {
        m_top = *node;
        RunningCopies::shared().setEntry(m_id, node->id);
        return findWay();
    }
    return {};
}

void HiddenEntry::setThere()
{
    m_hasEntry = true;
}

void HiddenEntry::addLeft(const QByteArray& name)
{
    m_left.append(name);
}

const QByteArray& HiddenEntry::name() const
{
    return m_private;
}

bool HiddenEntry::isThere() const
{
    if (!m_hasEntry) {
        return false;
    }
    const auto now = freshNodeAt(m_target.get(), m_private);
    return now ? now->id == m_top.id : now.error() != ENOENT;
}

CopiedEntry HiddenEntry::entry() const
{
    return {m_private, m_top, {}, m_hasSureId};
}

QByteArrayList HiddenEntry::names() const
{
    QByteArrayList names;
    if (m_hasEntry && nodeAt(m_target.get(), m_private).error_or(0) != ENOENT) {
        names.append(m_private);
    }
    return names + m_left;
}

std::expected<CopiedEntry, CopyFault> HiddenEntry::takeName(int first, int last)
{
    const NumberedName numbered = numberedName(m_newName, S_ISDIR(m_top.mode));
    std::expected<CopiedEntry, CopyFault> named = std::unexpected(CopyFault{Kind::Target, EEXIST, m_faultName});
    for (int number = first; number <= last && isTaken(named) && !m_unseen; ++number) {
        named = takeExactName(numbered.withNumber(number));
    }
    return named;
}

std::expected<CopiedEntry, CopyFault> HiddenEntry::takeExactName(const QByteArray& name)
{
    if (auto placed = checkPlace(m_place); !placed) {
        placed.error().path = m_faultName;
        return std::unexpected(std::move(placed.error()));
    }
    std::expected<Linked, int> moved;
    if (m_usesLink) {
        moved = moveWithLink(m_target.get(), m_private, name, m_top.id, !m_hasSureId);
    } else if (const auto renamed = moveKnown(m_target.get(), m_private, m_target.get(), name, m_top.id); !renamed) {
        moved = std::unexpected(renamed.error());
    }
    if (!moved) {
        moved = lookAfterFault(name, moved.error());
    }
    if (!moved) {
        const int error = moved.error();
        return std::unexpected(CopyFault{error == EINVAL ? Kind::NameRefused : Kind::Target, error, m_faultName});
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

bool HiddenEntry::hasSafeRename() const
{
    return !m_usesLink;
}

const std::optional<CopiedEntry>& HiddenEntry::unseen() const
{
    return m_unseen;
}

QByteArrayList HiddenEntry::discard()
{
    QByteArrayList left;
    if (m_hasEntry) {
        std::ranges::sort(m_made);
        for (const QByteArray& name : {m_private, m_second}) {
            if (!name.isEmpty() && !remove(name)) {
                left.append(name);
            }
        }
    }
    return left + m_left;
}

/// Gives an entry another name with a second hard link. It never replaces an
/// entry too, and it is there for disks that do not know `RENAME_NOREPLACE`.
///
/// `own` is the id of the entry at the old name. The old name goes only when it has
/// this id after the link. `numbersNames` allows another id at the new name.
std::expected<HiddenEntry::Linked, int> HiddenEntry::moveWithLink(int folder, const QByteArray& from,
                                                                  const QByteArray& to, const NodeId& own,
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

/// The disk can have given the name, also when the first look after it failed. It can also
/// have stopped between the two names.
std::expected<HiddenEntry::Linked, int> HiddenEntry::lookAfterFault(const QByteArray& name, int error)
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

/// Finds the call that will give the entry its name, before the long work. The
/// new hidden name has the name to give at its end, so a disk that refuses a
/// character tells it now.
Done HiddenEntry::findWay()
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

/// False when a part stays. Steps over each entry that it cannot take.
bool HiddenEntry::remove(const QByteArray& name) const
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
            ::fchmod(folder, 0700); // it can have its last rights already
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

} // namespace PhosphorServiceFiles
