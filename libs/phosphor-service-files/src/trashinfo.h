// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "descriptor.h"
#include "entrymove.h"

#include <QByteArray>

#include <expected>
#include <optional>

namespace PhosphorServiceFiles {

// The info files of a trash. One tells where an entry of the trash was. `info`
// is the open folder of these files, and `entry` is the name of the entry in
// the trash.

/// The longest name of an entry in the trash. The name of its info file is
/// longer.
inline constexpr qsizetype kMaxTrashNameBytes = 255 - qsizetype(sizeof(".trashinfo") - 1);

[[nodiscard]] QByteArray infoName(const QByteArray& entry);

/// The content for an entry that goes into the trash now. `path` has the exact
/// bytes of its old path.
[[nodiscard]] QByteArray infoText(const QByteArray& path);

/// An info file that this program made. Some disks forget the number of a file that
/// nobody has open. So `file` is the open file, and `id` is right as long as it is
/// open. `file` is not valid when the process has no descriptor left.
struct OwnInfo
{
    NodeId id;
    Descriptor file;
    /// The size of the file, and that without the line of `writeInfoUnsure()`.
    qint64 size = 0;
    qint64 sureSize = 0;
};

struct InfoFault
{
    /// An `errno` value.
    int error = 0;
    /// The name of a file that is at the new name after the fault. It is that of
    /// another program, or nobody can tell whose it is. Else empty.
    QByteArray left = {};
};

/// Tells in the reason that this file stays.
void tellLeft(ActionProblem& problem, const QByteArray& left);

/// Makes a new info file. The error is `EEXIST` when there is one, and that one is
/// not in `left`.
[[nodiscard]] std::expected<OwnInfo, InfoFault> writeInfo(const Descriptor& info, const QByteArray& entry,
                                                          const QByteArray& text);

/// The same, with one more line at the end. It tells that nobody knows yet if the right entry
/// is in the trash, so that a disk that fails or the end of the process cannot lose that. The
/// trash specification lets other programs ignore the line.
[[nodiscard]] std::expected<OwnInfo, InfoFault> writeInfoUnsure(const Descriptor& info, const QByteArray& entry,
                                                                const QByteArray& text);

/// The right entry is in the trash for sure. Takes the line of `writeInfoUnsure()` away. When
/// the disk refuses that, the line stays.
void confirmInfo(const OwnInfo& own);

/// The info file still has the line of `writeInfoUnsure()`. `id` is that of the info file. The
/// error is `ESTALE` when there is another one or none.
[[nodiscard]] std::expected<bool, int> isUnsure(const Descriptor& info, const QByteArray& entry, const NodeId& id);

/// Removes the info file, when it is still the one with this id. False when a file
/// can still have the name.
bool removeInfo(const Descriptor& info, const QByteArray& entry, const NodeId& id);
/// The same for an own one. It closes the file directly before the removal, because
/// some disks keep a removed file under another name while it is open.
bool removeInfo(const Descriptor& info, const QByteArray& entry, OwnInfo own);

/// The id of the info file of an entry, or nothing when it has none.
[[nodiscard]] std::expected<std::optional<NodeId>, int> infoOf(const Descriptor& info, const QByteArray& entry);

/// Gives an entry an info file for another name too: a link, or a copy on a
/// disk that has no links. `id` is that of the present one. When another file has
/// one of the names, the error is `ESTALE`. Gives the new one.
[[nodiscard]] std::expected<OwnInfo, InfoFault> copyInfo(const Descriptor& info, const QByteArray& from,
                                                         const NodeId& id, const QByteArray& to);

/// Writes a copy of the info file for another name, as `writeInfoUnsure()`. The rest is as for
/// `copyInfo()`.
[[nodiscard]] std::expected<OwnInfo, InfoFault> copyInfoUnsure(const Descriptor& info, const QByteArray& from,
                                                               const NodeId& id, const QByteArray& to);

} // namespace PhosphorServiceFiles
