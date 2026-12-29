// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"

#include <expected>

namespace PhosphorServiceFiles {

/// Writes the content of an open source to its disk, before the copy of a move reads it.
///
/// A program that has a file mapped can write into a page that was not written to the
/// disk yet, and the file then gets no new time. After the flush, the next such write
/// gives it one, so the comparison before the removal sees it. For that, the times must
/// be recorded before the flush.
///
/// A disk that refuses the call is no failure. An `errno` value tells a fault of the
/// disk. The right to read is enough.
[[nodiscard]] std::expected<void, int> flushFile(const Descriptor& file);
[[nodiscard]] std::expected<void, int> flushFolder(const Descriptor& folder);

} // namespace PhosphorServiceFiles
