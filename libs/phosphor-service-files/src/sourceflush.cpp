// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "sourceflush.h"

#include <cerrno>

#include <fcntl.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

std::expected<void, int> flushFile(const Descriptor& file)
{
    // Not fsync(): it also writes the journal of the disk, which takes milliseconds for
    // each new small file.
    if (::sync_file_range(file.get(), 0, 0,
                          SYNC_FILE_RANGE_WAIT_BEFORE | SYNC_FILE_RANGE_WRITE | SYNC_FILE_RANGE_WAIT_AFTER)
        == 0) {
        return {};
    }
    switch (const int error = errno) {
    case EINVAL:
    case EROFS:
    case ENOSYS:
    case ESPIPE:
    case EOPNOTSUPP:
        return {};
    default:
        return std::unexpected(error);
    }
}

} // namespace PhosphorServiceFiles
