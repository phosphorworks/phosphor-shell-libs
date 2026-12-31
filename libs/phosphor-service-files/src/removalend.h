// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "descriptor.h"
#include "entrymove.h"

#include <QByteArray>
#include <QString>

#include <cerrno>
#include <expected>

namespace PhosphorServiceFiles {

// A disk can delete an entry and still report an error, such as when it loses the answer of its
// server. A look at the name and at the open entry tells what the error left.

struct RemovalFault
{
    /// An `errno` value:
    ///
    /// - `ECANCELED`: `shouldStop` gave true. The rest of the entry stays.
    /// - `EXDEV`: another file system is mounted in it. That one is not touched.
    /// - `ESTALE`: another program moved or replaced the entry or a folder in it.
    int error = 0;
    /// Something of the entry is gone.
    bool isPartial = false;
    /// The disk reported `error` for the entry itself, and no look tells if the entry is deleted.
    bool isUnknown = false;
};

/// The entry itself, open so that a look can tell what an error left of it.
struct Held
{
    Descriptor entry;
    /// What it was then, or an `errno` value when it is not open.
    std::expected<Node, int> before = std::unexpected(EBADF);
};

/// Opens the entry `name` before its removal. It opens nothing on NFS, which does not delete a
/// file that is open. It gives such a file another name until the end.
[[nodiscard]] Held holdEntry(const Descriptor& folder, const QByteArray& name);

/// The removal of the entry itself gave this error. Nothing when the entry is deleted all the same.
/// `expected` is its id when it is not held.
[[nodiscard]] std::expected<void, RemovalFault> endOf(const Descriptor& parent, const QByteArray& name,
                                                      const Held& held, const NodeId& expected, RemovalFault fault);

/// The problem of a removal with `RemovalFault::isUnknown`. It does not say that another program did
/// something. `what` is as in `systemProblem()`.
[[nodiscard]] ActionProblem unknownEnd(int error, const QString& what);

} // namespace PhosphorServiceFiles
