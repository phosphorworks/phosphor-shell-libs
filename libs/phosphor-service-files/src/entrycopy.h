// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "copyfault.h"
#include "descriptor.h"
#include "entrymove.h"
#include "filecopy.h"
#include "nametext.h"

#include <QByteArray>
#include <QByteArrayList>
#include <QtClassHelperMacros>

#include <expected>
#include <functional>
#include <memory>
#include <optional>

namespace PhosphorServiceFiles {

class TreeRecord;

/// An entry to copy.
struct CopySource
{
    /// The open folder that holds it.
    const Descriptor& folder;
    QByteArray name;
};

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

struct CopyProgress
{
    CopyMeter meter;
    /// The copy begins with an entry, or with one that is in it.
    std::function<void(const QByteArray& name)> onEntry;
};

enum class Durability : quint8 {
    /// The kernel writes the copy when it wants.
    Cached,
    /// Each file and each folder is written to the disk before `make()` ends.
    /// `syncFolder()` must follow for the new name. The files of the source are written
    /// to their disk too, before they are read, so that a later write into one is seen
    /// (`flushFile()`).
    Synced,
};

/// One copy of one entry with all that is in it, into the open folder `target`.
///
/// The copy has a private, hidden name until it is complete. Only this user can
/// read it until then. Then it gets its name with a call that never replaces an
/// entry. The arguments must live as long as the object.
///
/// Call `discard()` after each failure, also when the caller drops a complete
/// copy.
class EntryCopy
{
public:
    /// `newName` is the name to give, normally that of the source.
    EntryCopy(const CopySource& source, const QByteArray& newName, const CopyTarget& target,
              const CopyProgress& progress, Durability durability);
    Q_DISABLE_COPY_MOVE(EntryCopy)
    ~EntryCopy();

    /// Makes the copy with its hidden name.
    [[nodiscard]] std::expected<void, CopyFault> make();
    /// Gives the complete copy its new name. When it is taken, the next number is
    /// tried, from `first` to `last`. 1 is the name with no number.
    [[nodiscard]] std::expected<CopiedEntry, CopyFault> takeName(int first, int last);
    /// Gives it this name only.
    [[nodiscard]] std::expected<CopiedEntry, CopyFault> takeExactName(const QByteArray& name);
    /// False when the name comes with a second hard link.
    [[nodiscard]] bool hasSafeRename() const;
    /// All of the source is in the copy, and the copy is still at its hidden name. It can
    /// be so after a failure too.
    [[nodiscard]] bool isComplete() const;
    /// The source is there, and nothing of it changed since the copy read it. False too
    /// when it cannot be read. Without that, a complete copy can be the only one, so it
    /// must stay.
    [[nodiscard]] bool isSourceAsRead() const;
    /// The complete copy has what is in the record, and nothing else. Each entry that the
    /// copy had open was the recorded one, with the same state before its first byte and
    /// after its last one. Only `Durability::Synced` looks after the last byte, and
    /// without it the answer is no.
    [[nodiscard]] bool hasRead(const TreeRecord& record) const;
    /// The id of the entry that the copy had open as its source. Empty before `make()`.
    [[nodiscard]] NodeId readId() const;
    /// The complete copy with its hidden name.
    [[nodiscard]] CopiedEntry hiddenEntry() const;
    /// The complete copy, when `takeName()` failed and the copy possibly has its name. `left` has
    /// the hidden name when that can still be there.
    [[nodiscard]] const std::optional<CopiedEntry>& unseenEntry() const;
    /// The hidden names that a copy has when the caller lets it stay.
    [[nodiscard]] QByteArrayList hiddenNames() const;
    /// Removes only what this copy made. What another program put into the hidden
    /// folder stays there. Gives the hidden names of what could not be removed.
    [[nodiscard]] QByteArrayList discard();

private:
    class Work;
    std::unique_ptr<Work> m_work;
};

} // namespace PhosphorServiceFiles
