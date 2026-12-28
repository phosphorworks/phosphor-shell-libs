// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"
#include "entrymove.h"

#include <QByteArray>

#include <expected>
#include <optional>

namespace PhosphorServiceFiles {

// The info files of a trash. One tells where an entry of the trash was. `info`
// is the open folder of these files, and `entry` is the name of the entry in
// the trash. An error is an `errno` value.

/// The longest name of an entry in the trash. The name of its info file is
/// longer.
inline constexpr qsizetype kMaxTrashNameBytes = 255 - qsizetype(sizeof(".trashinfo") - 1);

[[nodiscard]] QByteArray infoName(const QByteArray& entry);

/// The content for an entry that goes into the trash now. `path` has the exact
/// bytes of its old path.
[[nodiscard]] QByteArray infoText(const QByteArray& path);

/// Makes a new info file. The error is `EEXIST` when there is one. After each
/// error, no file stays.
[[nodiscard]] std::expected<NodeId, int> writeInfo(const Descriptor& info, const QByteArray& entry,
                                                   const QByteArray& text);

/// Removes the info file, when it is still the one with this id.
void removeInfo(const Descriptor& info, const QByteArray& entry, const NodeId& id);

/// The id of the info file of an entry, or nothing when it has none.
[[nodiscard]] std::expected<std::optional<NodeId>, int> infoOf(const Descriptor& info, const QByteArray& entry);

/// Gives an entry an info file for another name too: a link, or a copy on a
/// disk that has no links. Gives the id of the new one.
[[nodiscard]] std::expected<NodeId, int> copyInfo(const Descriptor& info, const QByteArray& from, const QByteArray& to);

} // namespace PhosphorServiceFiles
