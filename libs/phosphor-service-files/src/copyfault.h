// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "descriptor.h"

#include <QByteArray>

namespace PhosphorServiceFiles {

/// Why a copy ended early.
struct CopyFault
{
    enum class Kind : quint8 {
        /// A call that reads failed. `error` is its `errno` value.
        Source,
        /// A call that writes failed. `error` is its `errno` value.
        Target,
        /// The target folder is in the folder to copy, or is that folder.
        IntoItself,
        /// Another disk or folder is mounted in the folder to copy.
        OtherMount,
        /// A pipe, a socket or a device. It is never opened.
        SpecialFile,
        /// Another program changed or moved what the copy works on.
        Changed,
        /// Another program put its own entry in the place of the complete copy.
        /// `path` is the name of that entry.
        Replaced,
        /// The target folder is not at its path any more, or another one is there.
        TargetMoved,
        /// The path of the target folder cannot be read, so nobody knows if the folder is
        /// there. `error` is the `errno` value.
        PlaceUnknown,
        /// A file with no size that has no end.
        Endless,
        /// The target disk refuses a character of the name, or takes two names
        /// of one folder for the same.
        NameRefused,
        /// No archive can hold the name of the entry, because each program would show another one.
        NameNotPackable,
        /// The source cannot be removed after the copy. `error` is the `errno`
        /// value.
        Removal,
        /// The rename of a move failed. `error` is its `errno` value.
        Rename,
        /// The entry is in the one that it would replace.
        InsideReplaced,
        /// The call also needs the entry that this one would replace. `path` is the
        /// name of what it needs.
        NeedsReplaced,
        /// A trash of the user is in the folder that the entry would replace.
        TrashInReplaced,
        /// The entry to replace cannot be read, or another program changed it during the look.
        /// `error` is the `errno` value, or 0.
        ReplacedUnknown,
        /// The entry to replace has no trash.
        NoTrash,
        /// The target disk has no call that never replaces a file.
        CannotPromise,
        Canceled,
    };

    Kind kind = Kind::Source;
    int error = 0;
    /// The entry with the fault. It starts with the name of the entry to copy.
    QByteArray path = {};
};

/// Why the source of a move cannot be removed.
[[nodiscard]] QString removalText(int error);

/// What a fault means for the user. `target` is the open target folder, and
/// `name` is the entry to copy or to move.
[[nodiscard]] ActionProblem copyProblem(const Descriptor& target, const CopyFault& fault, const QByteArray& name,
                                        bool isMove);

/// The same for a new archive with the name `archive`. Each fault of an entry has its path.
[[nodiscard]] ActionProblem packProblem(const Descriptor& target, const CopyFault& fault, const QByteArray& archive);

/// Where the target folder is after a fault of `checkPlace()`. `AtItsPlace` for each other one.
[[nodiscard]] TargetFolder placeAfter(const Descriptor& target, const CopyFault& fault);

/// True when each other entry would fail in the same way: the disk is full or
/// read-only, or the folder is gone or has another place.
[[nodiscard]] bool stopsEachCopy(const CopyFault& fault, const ActionProblem& problem);

} // namespace PhosphorServiceFiles
