// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"

#include <QByteArray>

#include <expected>

namespace PhosphorServiceFiles {

/// The largest `.desktop` file that this library reads.
inline constexpr qint64 kMaxDesktopFileBytes = 1024 * 1024;

enum class Limit : quint8 {
    /// A larger file gives `EFBIG`.
    Refuse,
    /// A larger file gives its first bytes.
    Truncate,
};

/// Opens a file of the open folder, through a link too. It works with the
/// exact bytes of the name, which a path in a QString can lose. It never waits
/// for a FIFO that took the place of the file. `flags` can add `O_NOFOLLOW`. The
/// error is an `errno` value.
[[nodiscard]] std::expected<Descriptor, int> openToRead(int folder, const QByteArray& name, int flags = 0);

/// Reads an open file from its start. The error is an `errno` value, and
/// `EINVAL` tells that it is no regular file.
[[nodiscard]] std::expected<QByteArray, int> readContent(const Descriptor& file, qint64 maxBytes, Limit limit);

/// Writes the content, and waits until it is on the disk. The result is an
/// `errno` value, or 0.
[[nodiscard]] int writeAll(const Descriptor& file, const QByteArray& content);

} // namespace PhosphorServiceFiles
