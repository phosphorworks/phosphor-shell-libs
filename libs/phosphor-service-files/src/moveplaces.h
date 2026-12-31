// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// What is where when a copy or a move ends with a failure. A doubt is never a promise: an entry
// that the disk does not show counts as gone, and the other one as not surely complete.

#pragma once

#include "descriptor.h"
#include "entrycopy.h"
#include "treerecord.h"

#include <PhosphorServiceFiles/FileEntry.h>

#include <QString>

#include <functional>

namespace PhosphorServiceFiles {

/// What a look at the new one finds.
struct NewEntry
{
    enum class State : quint8 {
        There,
        /// An entry has the name, and the disk cannot tell if another program put it there.
        NotSure,
        /// The look failed. `error` is the `errno` value.
        Unreadable,
        /// Another program put its own entry there.
        Replaced,
        Gone,
    };

    State state = State::Gone;
    int error = 0;

    [[nodiscard]] bool isTaken() const
    {
        return state == State::Replaced || state == State::Gone;
    }
};

[[nodiscard]] NewEntry lookAtNew(const CopyTarget& target, const CopiedEntry& copy);

/// What the looks at the original show.
enum class Original : quint8 {
    /// It has its name, or another name or place. An entry that another program put at the name
    /// counts too, such as after a save that makes a new file.
    There,
    /// As `There`, and a part of it is missing.
    Partial,
    Gone,
    /// The disk does not tell it, such as after a read error.
    Unknown,
};

[[nodiscard]] Original lookForOriginal(const Descriptor& folder, const QByteArray& name, const OpenEntry& entry);
/// The same, and it looks for each part of `known` too. Only this one gives `Partial`.
[[nodiscard]] Original lookForParts(const Descriptor& folder, const QByteArray& name, const OpenEntry& entry,
                                    const TreeRecord& known, const std::function<bool()>& shouldStop);

struct MovePlaces
{
    FileOutcome outcome = FileOutcome::Unchanged;
    bool isNewComplete = false;
    /// See `FileActionFailure::canOriginalBeThere`.
    bool canOriginalBeThere = false;
    /// The end of a sentence for the reason of the failure.
    QString text;
};

/// `hasAll` is true when the new one got all that the original had, and its disk confirmed
/// that.
[[nodiscard]] MovePlaces placesOf(const NewEntry& made, Original original, bool hasAll);

} // namespace PhosphorServiceFiles
