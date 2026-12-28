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

#include <expected>
#include <functional>

namespace PhosphorServiceFiles {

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

/// The fault is `TargetMoved` when the path does not lead to the open folder.
[[nodiscard]] std::expected<void, CopyFault> checkPlace(const CopyTarget& target);

/// An entry that a copy made. Its undo moves it to the trash.
struct CopiedEntry
{
    QByteArray name;
    /// As it was at the end of the copy.
    Node node;
    /// The hidden names beside it that could not be removed.
    QByteArrayList left = {};
};

/// Why an entry has no copy.
struct CopyFailure
{
    CopyFault fault;
    /// The hidden names of what could not be removed again.
    QByteArrayList left = {};
};

struct CopyProgress
{
    CopyMeter meter;
    /// The copy begins with an entry, or with one that is in it.
    std::function<void(const QByteArray& name)> onEntry;
};

/// Copies an entry with all that is in it into another folder.
///
/// The copy has a private, hidden name until it is complete. Only this user can
/// read it until then. Then it gets its name with a call that never replaces an
/// entry. When the name is taken, it gets the next number. `first` is the first
/// number to try, and 1 is the name with no number.
///
/// After a failure, only what this copy made goes away again. What another
/// program put into the hidden folder stays there.
[[nodiscard]] std::expected<CopiedEntry, CopyFailure> copyEntry(const CopySource& source, const CopyTarget& target,
                                                                int first, const CopyProgress& progress);

} // namespace PhosphorServiceFiles
