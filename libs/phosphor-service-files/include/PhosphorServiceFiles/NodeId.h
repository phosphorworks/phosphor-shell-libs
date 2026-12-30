// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QString>
#include <QtTypes>

#include <compare>
#include <optional>

namespace PhosphorServiceFiles {

/// What tells one file from another one. The time of birth shows a new file
/// that got the inode of a removed one. It is 0 when the disk has none.
///
/// Two ids are of the same file only when all fields are equal. So an id with a time of
/// birth and one without it are never the same. All hard links of a file have one id.
struct NodeId
{
    quint32 deviceMajor = 0;
    quint32 deviceMinor = 0;
    /// 0 when the entry could not be read.
    quint64 inode = 0;
    /// Nanoseconds since 1970.
    qint64 born = 0;

    [[nodiscard]] auto operator<=>(const NodeId&) const = default;
};

/// The id as text, because a number of QML cannot hold an inode of 64 bits. Empty
/// when the inode is 0.
[[nodiscard]] PHOSPHORSERVICEFILES_EXPORT QString toText(const NodeId& id);
/// Reads only a text that `toText()` can give. Each other one gives nothing.
[[nodiscard]] PHOSPHORSERVICEFILES_EXPORT std::optional<NodeId> nodeIdFromText(const QString& text);

} // namespace PhosphorServiceFiles
