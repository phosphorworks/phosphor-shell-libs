// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"
#include "entrymove.h"

#include <QByteArray>

#include <expected>
#include <functional>

namespace PhosphorServiceFiles {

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

/// Removes an entry with all that is in it. `expected` is what the caller found
/// at the name. A folder is removed only when it is still that one. For a file,
/// the caller looks directly before, and no call can do both.
///
/// It works with open folders, one at a time, so a deep tree takes no stack
/// and no more descriptors. A link is removed and never followed. A folder of
/// the user gets the rights that its removal needs.
///
/// A disk can delete an entry and report an error. The entry counts as removed when a look
/// proves it.
[[nodiscard]] std::expected<void, RemovalFault> removeTree(const Descriptor& parent, const QByteArray& name,
                                                           const Node& expected,
                                                           const std::function<bool()>& shouldStop);

} // namespace PhosphorServiceFiles
