// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "copyfault.h"
#include "descriptor.h"
#include "entrymove.h"

#include <QByteArray>
#include <QByteArrayList>
#include <QtClassHelperMacros>

#include <expected>
#include <optional>
#include <vector>

namespace PhosphorServiceFiles {

/// The folder that gets a copy.
struct CopyTarget
{
    /// The open folder.
    const Descriptor& folder;
    const Node& node;
    /// Its path. The user can give the folder another place during the work, such as
    /// the trash.
    const QByteArray& path;
};

/// The fault is `TargetMoved` when the path does not lead to the open folder, and
/// `PlaceUnknown` when it cannot be read.
[[nodiscard]] std::expected<void, CopyFault> checkPlace(const CopyTarget& target);
/// Where the target folder is now, for a failure that left something in it.
[[nodiscard]] TargetFolder placeOf(const CopyTarget& target);

/// An entry that a copy made. Its undo moves it to the trash.
struct CopiedEntry
{
    QByteArray name;
    /// As it was at the end of the copy.
    Node node;
    /// The hidden names beside it that could not be removed.
    QByteArrayList left = {};
    /// The disk can tell this entry from one that another program put at its name.
    bool hasSureId = true;
};

/// A new entry with a private, hidden name in the folder `target`, until it is complete.
///
/// The caller makes the entry with the name that `begin()` gives, and tells it to
/// `keep()`. The entry can be a folder. The caller then tells each entry in it too.
/// When all of it is there, a name call gives the entry its name and never replaces an
/// entry. After a failure, `discard()` removes the entries that `keep()` got, and nothing
/// else. `target` and what it refers to must live as long as the object.
class HiddenEntry
{
public:
    /// `newName` is the name to give. `faultName` is the entry that a fault of a name call
    /// names.
    HiddenEntry(const CopyTarget& target, QByteArray newName, QByteArray faultName);
    Q_DISABLE_COPY_MOVE(HiddenEntry)
    ~HiddenEntry();

    /// Gives the hidden name for the entry to make. Call it one time.
    QByteArray begin();
    /// Keeps the id of a new entry, so that a failure can remove it again. The first one is
    /// the hidden entry, and it can get another hidden name now. An error in `node` means
    /// that the entry is there and that its id is not known.
    [[nodiscard]] std::expected<void, CopyFault> keep(const std::expected<Node, int>& node);
    /// An entry that the caller made is there, and `keep()` does not get it.
    void setThere();
    /// Adds a hidden name that stays in each case.
    void addLeft(const QByteArray& name);

    /// The hidden name. Empty before `begin()`.
    [[nodiscard]] const QByteArray& name() const;
    /// The entry is still at its hidden name. True too when the look fails, so that nobody
    /// removes it. It counts only for an entry whose id `keep()` got.
    [[nodiscard]] bool isThere() const;
    /// The entry with its hidden name.
    [[nodiscard]] CopiedEntry entry() const;
    /// The hidden names that are there when the caller lets the entry stay.
    [[nodiscard]] QByteArrayList names() const;

    /// Gives the entry its new name. When it is taken, the next number is tried, from
    /// `first` to `last`. 1 is the name with no number.
    [[nodiscard]] std::expected<CopiedEntry, CopyFault> takeName(int first, int last);
    /// Gives it this name only.
    [[nodiscard]] std::expected<CopiedEntry, CopyFault> takeExactName(const QByteArray& name);
    /// False when the name comes with a second hard link.
    [[nodiscard]] bool hasSafeRename() const;
    /// The entry, when a name call failed and the entry possibly has its name. `left` has
    /// the hidden name when that can still be there.
    [[nodiscard]] const std::optional<CopiedEntry>& unseen() const;

    /// Removes only the entries that `keep()` got. What another program put into a hidden
    /// folder stays there. Close each open file and folder of the entry before the call.
    /// Gives the hidden names of what could not be removed.
    [[nodiscard]] QByteArrayList discard();

private:
    /// What a second hard link led to.
    struct Linked;
    [[nodiscard]] static std::expected<Linked, int>
    moveWithLink(int folder, const QByteArray& from, const QByteArray& to, const NodeId& own, bool numbersNames);
    [[nodiscard]] std::expected<void, CopyFault> findWay();
    [[nodiscard]] std::expected<Linked, int> lookAfterFault(const QByteArray& name, int error);
    [[nodiscard]] bool remove(const QByteArray& name) const;

    const CopyTarget& m_place;
    const Descriptor& m_target;
    const QByteArray m_newName;
    const QByteArray m_faultName;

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
    /// False on a disk that gives each name its own id.
    bool m_hasSureId = true;
    /// Only on such a disk: the entry with the hidden name.
    Descriptor m_open;
    /// Each entry that the caller made.
    std::vector<NodeId> m_made;
    /// Hidden names that stay in each case.
    QByteArrayList m_left;
    /// The complete entry, when it can have its name and no look proved it.
    std::optional<CopiedEntry> m_unseen;
};

} // namespace PhosphorServiceFiles
