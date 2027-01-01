// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"
#include "entrymove.h"

#include <QByteArray>

#include <functional>
#include <optional>
#include <set>

namespace PhosphorServiceFiles {

/// The bytes of all regular files in an entry, with the limits of `removeTree()`: it
/// follows no link and enters no other mount. It changes nothing.
///
/// `expected` is what the caller found at the name. There is no size when a part cannot
/// be read or is on another mount, when another program moves a folder during the count, and
/// when `shouldStop` gives true. So a size is never that of only a part. It mounts no disk
/// that is mounted only on demand.
///
/// With no `linked`, the size is what a removal frees. There is none then when a file has more
/// than one hard link, because it stays on the disk with another name. With `linked`, such a
/// file counts one time. It remembers these files, also for the next entry.
///
/// It has one folder open at a time, so a deep tree takes no stack and no more
/// descriptors.
[[nodiscard]] std::optional<quint64> sizeOfTree(const Descriptor& parent, const QByteArray& name,
                                                const NodeId& expected, const std::function<bool()>& shouldStop,
                                                std::set<NodeId>* linked = nullptr);

/// The sum, or nothing when it is too large for the type.
[[nodiscard]] std::optional<quint64> addSizes(quint64 size, quint64 more);

} // namespace PhosphorServiceFiles
