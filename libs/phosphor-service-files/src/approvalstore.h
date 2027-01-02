// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QByteArrayList>
#include <QByteArrayView>
#include <QString>

#include <expected>

namespace PhosphorServiceFiles {

// The store of the `.desktop` files that the user allowed to start. It keeps
// the key of each one (`approvalKey()`), and no name.

/// The most approvals of a store. A new one then takes the place of the oldest.
inline constexpr qsizetype kMaxApprovals = 4096;

/// Why the store was not read or not changed.
struct StoreProblem
{
    /// An `errno` value, or 0 when the system reported no error, as for a store that is damaged.
    int error = 0;
    /// English, for a log.
    QString reason;
};

/// The keys in the store, the newest last. A missing store has none, and so
/// has an empty path. An error tells that the store cannot be read,
/// is damaged, comes from a newer version, belongs to another user, or others
/// can write it. Then nothing is allowed.
[[nodiscard]] std::expected<QByteArrayList, StoreProblem> readApprovals(const QString& path);

enum class Approval : quint8 {
    Give,
    Take,
};

/// Changes one approval. A new one is the newest, also when it was there. It reads the store again under a lock, so
/// another program or object that uses the store loses nothing. A store that cannot be read is not written over. After
/// an error, the store is as before, or it is a new one that allows nothing: some disks give a file another owner or
/// other rights, and the store then does not count.
[[nodiscard]] std::expected<void, StoreProblem> changeApproval(const QString& path, const QByteArray& digest,
                                                               Approval change);

} // namespace PhosphorServiceFiles
