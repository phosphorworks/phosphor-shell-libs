// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/NodeId.h>

#include <QStringList>

namespace PhosphorServiceFiles {

QString toText(const NodeId& id)
{
    if (id.inode == 0) {
        return {};
    }
    return QStringLiteral("%1:%2:%3:%4").arg(id.deviceMajor).arg(id.deviceMinor).arg(id.inode).arg(id.born);
}

std::optional<NodeId> nodeIdFromText(const QString& text)
{
    const QStringList parts = text.split(u':');
    if (parts.size() != 4) {
        return std::nullopt;
    }
    const NodeId id{parts[0].toUInt(), parts[1].toUInt(), parts[2].toULongLong(), parts[3].toLongLong()};
    // A part that is no number, is too large or has another form gives another text.
    return id.inode != 0 && toText(id) == text ? std::optional(id) : std::nullopt;
}

} // namespace PhosphorServiceFiles
