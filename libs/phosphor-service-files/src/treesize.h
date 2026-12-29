// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"
#include "entrymove.h"

#include <QByteArray>

#include <functional>
#include <optional>

namespace PhosphorServiceFiles {

/// The bytes of all regular files in an entry, with the limits of `removeTree()`: it
/// follows no link and enters no other mount. It changes nothing.
///
/// `expected` is what the caller found at the name. There is no size when a part cannot
/// be read or is on another mount, when a file has more than one hard link, when another
/// program moves a folder during the count, and when `shouldStop` gives true. So a size
/// is never that of only a part, and never that of a file that stays on the disk with
/// another name.
///
/// It has one folder open at a time, so a deep tree takes no stack and no more
/// descriptors.
[[nodiscard]] std::optional<quint64> sizeOfTree(const Descriptor& parent, const QByteArray& name,
                                                const NodeId& expected, const std::function<bool()>& shouldStop);

/// The sum, or nothing when it is too large for the type.
[[nodiscard]] std::optional<quint64> addSizes(quint64 size, quint64 more);

} // namespace PhosphorServiceFiles
